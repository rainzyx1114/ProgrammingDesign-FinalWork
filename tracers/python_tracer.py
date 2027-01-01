"""Python execution tracer: runs a user script under sys.settrace and emits one
structured NDJSON snapshot per line/call/return/exception event.

Usage:
    python python_tracer.py <script.py> [--step-limit N] [--timeout-ms N]

sys.settrace is used rather than sys.monitoring: semantics are identical on
3.12/3.13, it gives line events plus frame locals directly, and the speed
advantage of monitoring is irrelevant under a 2000-step budget.

Only frames whose code filename is the user script are traced, so stdlib and
importlib internals never appear in the trace.
"""

import argparse
import os
import runpy
import sys
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ds_common as ds


class BudgetExceeded(Exception):
    """Raised from the trace hook to unwind the program when a guard trips."""


class StdoutTee:
    """Buffers program stdout so it reaches the host only as per-step stdoutDelta."""

    def __init__(self, original):
        self._original = original
        self._parts = []

    def write(self, text):
        self._parts.append(text)
        return len(text)

    def flush(self):
        return self._original.flush()

    def drain(self):
        text = "".join(self._parts)
        self._parts.clear()
        return text

    def __getattr__(self, name):
        return getattr(self._original, name)


def install_heap_hints(hints):
    """Mark lists used as heaps. heapq has no distinct type, so the only honest
    signal is that heappush/heappop was called on that list."""
    try:
        import heapq
    except ImportError:
        return
    for name in ("heappush", "heappop", "heapify", "heappushpop", "heapreplace"):
        original = getattr(heapq, name, None)
        if original is None:
            continue

        def make_wrapper(fn):
            def wrapper(heap, *args, **kwargs):
                hints[id(heap)] = ds.CK_HEAP
                return fn(heap, *args, **kwargs)
            return wrapper

        setattr(heapq, name, make_wrapper(original))


def frame_depth(frame):
    depth = 0
    f = frame.f_back
    while f is not None and depth < 256:
        depth += 1
        f = f.f_back
    return depth


class Tracer:
    def __init__(self, target, step_limit, timeout_ms):
        self.target = target
        self.registry = ds.IdentityRegistry()
        self.budget = ds.Budget(step_limit, timeout_ms)
        self.heap_hints = {}
        self.prev_objects = []
        self.last_frames = []
        self.tee = None
        self.stopped = False

    def snapshot(self, frame, event, diagnostic=""):
        builder = ds.SnapshotBuilder(self.registry)
        for identity, hint in self.heap_hints.items():
            builder.set_hint(identity, hint)

        frames = []
        f = frame
        index = 0
        hidden = 0
        while f is not None:
            if f.f_code.co_filename == self.target:
                if index < ds.MAX_FRAMES:
                    frames.append(builder.frame(f, index))
                    index += 1
                else:
                    hidden += 1
            f = f.f_back
        if hidden:
            frames.append({"frameId": "f%d" % index,
                           "function": "…（另有 %d 层调用未显示）" % hidden,
                           "line": 0, "locals": []})

        objects = builder.objects
        added, removed, changed = ds.diff_ids(self.prev_objects, objects)
        self.prev_objects = objects
        self.last_frames = frames

        delta = self.tee.drain() if self.tee is not None else ""
        ds.emit_step({
            "event": event,
            "line": frame.f_lineno,
            "function": frame.f_code.co_name,
            "frames": frames,
            "objects": objects,
            "addedIds": added,
            "removedIds": removed,
            "changedIds": changed,
            "stdoutDelta": delta,
            "diagnostic": diagnostic,
        })

    def hook(self, frame, event, arg):
        if self.stopped:
            return None
        if frame.f_code.co_filename != self.target:
            return None

        depth = frame_depth(frame)
        exceeded = self.budget.tick(depth)
        if exceeded:
            self.stopped = True
            ds.emit_diagnostic(exceeded[0], exceeded[1], frame.f_lineno)
            sys.settrace(None)
            raise BudgetExceeded(exceeded[1])

        if event == "call":
            self.snapshot(frame, "call")
        elif event == "line":
            self.snapshot(frame, "line")
        elif event == "return":
            self.snapshot(frame, "return")
        elif event == "exception":
            exc_type, exc_value, _ = arg
            text = "%s: %s" % (getattr(exc_type, "__name__", "Exception"), exc_value)
            self.snapshot(frame, "exception", text)
        return self.hook


def main():
    # Redirected Windows stdout defaults to the ANSI code page; force UTF-8 so
    # program prints and tracebacks survive the pipe to the host.
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding="utf-8")
        except (AttributeError, ValueError):
            pass

    parser = argparse.ArgumentParser(description="Trace a Python script for visualization.")
    parser.add_argument("script")
    parser.add_argument("--step-limit", type=int, default=2000)
    parser.add_argument("--timeout-ms", type=int, default=15000)
    args = parser.parse_args()

    target = os.path.realpath(args.script)
    if not os.path.isfile(target):
        ds.emit_meta("python", "python_tracer")
        ds.emit_diagnostic("runtime_error", "找不到脚本: %s" % target)
        ds.emit_end()
        return 2

    real_stdout = sys.stdout
    ds.OUT = real_stdout
    ds.emit_meta("python", "python_tracer")

    tracer = Tracer(target, args.step_limit, args.timeout_ms)
    tracer.tee = StdoutTee(real_stdout)
    install_heap_hints(tracer.heap_hints)

    sys.stdout = tracer.tee
    exit_code = 0
    try:
        sys.settrace(tracer.hook)
        runpy.run_path(target, run_name="__main__")
    except BudgetExceeded:
        pass
    except SystemExit as e:
        exit_code = e.code if isinstance(e.code, int) else 0
    except BaseException:
        exit_code = 1
        etype, evalue, etb = sys.exc_info()
        line = -1
        if etb is not None:
            tb = etb
            while tb.tb_next is not None:
                tb = tb.tb_next
            if tb.tb_frame.f_code.co_filename == target:
                line = tb.tb_lineno
        text = "".join(traceback.format_exception_only(etype, evalue)).strip()
        ds.emit_diagnostic("runtime_error", text, line)
    finally:
        sys.settrace(None)
        sys.stdout = real_stdout
        remaining = tracer.tee.drain()
        ds.emit_step({"event": "program_end", "line": 0, "function": "",
                      "frames": tracer.last_frames, "objects": tracer.prev_objects,
                      "addedIds": [], "removedIds": [], "changedIds": [],
                      "stdoutDelta": remaining, "diagnostic": ""})
        ds.emit_end()
    return exit_code


if __name__ == "__main__":
    sys.exit(main())