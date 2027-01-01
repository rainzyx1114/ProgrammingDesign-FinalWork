"""Tracer boundary tests, known-answer example checks and golden replay.

Drives the Qt-free ds_run CLI, so the whole trace pipeline (backend -> NDJSON
-> inference -> JSON) is exercised without a display. GDB and Python-tracer
sections are skipped with a reason when the toolchain is missing; the
interpreter and golden sections always run.

Usage: python run_tracer_tests.py [--ds-run PATH]
"""

import argparse
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
PROGRAMS = os.path.join(HERE, "programs")
EXAMPLES = os.path.join(REPO, "examples")
GOLDEN = os.path.join(REPO, "tests", "golden")
TRACERS = os.path.join(REPO, "tracers")

CHECKS = 0
FAILURES = []


def check(ok, label):
    global CHECKS
    CHECKS += 1
    if not ok:
        FAILURES.append(label)
        print("FAIL " + label)


def run_ds(ds_run, args, steps=2000, timeout=30000):
    cmd = [ds_run] + args + ["--steps", str(steps), "--timeout", str(timeout)]
    proc = subprocess.run(cmd, capture_output=True, cwd=REPO)
    try:
        return json.loads(proc.stdout.decode("utf-8")), proc
    except (ValueError, UnicodeDecodeError):
        print("  ds_run produced no JSON:", proc.stderr.decode("utf-8", "replace")[:400])
        return None, proc


def kinds(trace):
    return [d["kind"] for d in trace.get("diagnostics", [])]


def messages(trace):
    return " | ".join(d.get("message", "") for d in trace.get("diagnostics", []))


def objects(trace):
    for step in trace.get("steps", []):
        for obj in step.get("objects", []):
            yield obj


def final_locals(trace):
    out = {}
    steps = trace.get("steps", [])
    if not steps:
        return out
    for frame in steps[-1].get("frames", []):
        for var in frame.get("locals", []):
            out[var["name"]] = var["value"]
    return out


def find_object(trace, obj_id):
    steps = trace.get("steps", [])
    if not steps:
        return None
    for obj in steps[-1].get("objects", []):
        if obj["id"] == obj_id:
            return obj
    return None


def backend_available(ds_run, backend, hello):
    trace, _ = run_ds(ds_run, [hello, "--backend", backend])
    if trace is None:
        return False
    return "backend_unavailable" not in kinds(trace)


def boundary_python(ds_run):
    print("[python tracer boundaries]")
    p = lambda name: os.path.join(PROGRAMS, name)

    trace, _ = run_ds(ds_run, [p("empty.py"), "--backend", "python"])
    check(trace is not None and not kinds(trace), "py empty: no diagnostics")

    trace, _ = run_ds(ds_run, [p("syntax_error.py"), "--backend", "python"])
    check(trace is not None and kinds(trace) and "SyntaxError" in messages(trace),
          "py syntax error: reported")

    trace, _ = run_ds(ds_run, [p("infinite_loop.py"), "--backend", "python"], steps=100)
    check(trace is not None and "step_limit" in kinds(trace), "py infinite loop: step_limit")
    check(trace is not None and len(trace["steps"]) > 1, "py infinite loop: partial trace kept")

    trace, _ = run_ds(ds_run, [p("deep_recursion.py"), "--backend", "python"])
    check(trace is not None and "runtime_error" in kinds(trace) and "调用深度" in messages(trace),
          "py deep recursion: depth guard")
    check(trace is not None and len(trace["steps"]) > 100, "py deep recursion: frames traced")
    if trace:
        # Beyond MAX_FRAMES (64) the tracer collapses the rest into one marker
        # frame, so no step ever carries more than 65 frames.
        check(all(len(s.get("frames", [])) <= 65 for s in trace["steps"]),
              "py deep recursion: frames capped at 65")
        check(any(s.get("frames") and "未显示" in s["frames"][-1].get("function", "")
                  for s in trace["steps"]),
              "py deep recursion: hidden-frame marker present")

    trace, _ = run_ds(ds_run, [p("huge_list.py"), "--backend", "python"])
    check(trace is not None and not kinds(trace), "py huge list: completes")
    big = [o for o in objects(trace) if o.get("truncated")] if trace else []
    check(any(o.get("totalSize") == 5000 and len(o["elements"]) == 100 for o in big),
          "py huge list: truncated to 100 of 5000")

    trace, _ = run_ds(ds_run, [p("cyclic_ref.py"), "--backend", "python"])
    check(trace is not None and not kinds(trace), "py cyclic refs: completes")
    check(trace is not None and "cycle ok" in trace.get("stdoutFull", ""),
          "py cyclic refs: stdout")
    has_ref = False
    if trace:
        for step in trace["steps"]:
            for obj in step.get("objects", []):
                for e in obj.get("elements", []):
                    if e["value"].get("kind") == "ref":
                        has_ref = True
    check(has_ref, "py cyclic refs: reference edges recorded")

    trace, _ = run_ds(ds_run, [p("exception.py"), "--backend", "python"])
    check(trace is not None and "runtime_error" in kinds(trace)
          and "ValueError: boom" in messages(trace), "py exception: reported")
    check(trace is not None and len(trace["steps"]) > 1, "py exception: partial trace kept")

    trace, _ = run_ds(ds_run, [p("emoji_print.py"), "--backend", "python"])
    check(trace is not None and not kinds(trace), "py emoji: completes")
    check(trace is not None and "🚀" in trace.get("stdoutFull", ""),
          "py emoji: UTF-8 stdout survives the pipe")

    trace, _ = run_ds(ds_run, [p("systemexit_str.py"), "--backend", "python"])
    check(trace is not None and not kinds(trace),
          "py SystemExit(str): clean exit, no runtime_error")

    trace, _ = run_ds(ds_run, [p("timeout_loop.py"), "--backend", "python"], timeout=800)
    check(trace is not None and "timeout" in kinds(trace), "py timeout loop: timeout guard")
    check(trace is not None and len(trace["steps"]) > 0, "py timeout loop: partial trace kept")

    trace, _ = run_ds(ds_run, [p("json_error.py"), "--backend", "python"])
    check(trace is not None and "runtime_error" in kinds(trace)
          and "JSONDecodeError" in messages(trace), "py stdlib traceback: reported")
    if trace:
        # The deepest traceback frame lives in the json module, not the user
        # script, so the diagnostic honestly carries line -1.
        rt = [d for d in trace["diagnostics"] if d["kind"] == "runtime_error"]
        check(bool(rt) and rt[0].get("line") == -1, "py stdlib traceback: line -1 outside target")


def boundary_interpreter(ds_run):
    print("[interpreter boundaries]")
    p = lambda name: os.path.join(PROGRAMS, name)

    trace, _ = run_ds(ds_run, [p("empty.cpp"), "--backend", "interpreter"])
    check(trace is not None and not kinds(trace), "interp empty: no diagnostics")

    trace, _ = run_ds(ds_run, [p("interp_syntax.cpp"), "--backend", "interpreter"])
    check(trace is not None and "compile_error" in kinds(trace), "interp syntax error: compile_error")

    trace, _ = run_ds(ds_run, [p("interp_loop.cpp"), "--backend", "interpreter"], steps=100)
    check(trace is not None and "step_limit" in kinds(trace), "interp infinite loop: step_limit")
    check(trace is not None and len(trace["steps"]) > 0, "interp infinite loop: partial trace")

    trace, _ = run_ds(ds_run, [p("interp_runtime.cpp"), "--backend", "interpreter"])
    check(trace is not None and "runtime_error" in kinds(trace), "interp div-by-zero: runtime_error")
    check(trace is not None and len(trace["steps"]) > 0, "interp div-by-zero: partial trace kept")

    trace, _ = run_ds(ds_run, [p("hello.py"), "--backend", "interpreter"])
    check(trace is not None and "backend_unavailable" in kinds(trace),
          "interp python: honest backend_unavailable")


def boundary_gdb(ds_run):
    print("[gdb boundaries]")
    p = lambda name: os.path.join(PROGRAMS, name)

    trace, _ = run_ds(ds_run, [p("empty.cpp"), "--backend", "gdb"])
    check(trace is not None and not kinds(trace), "gdb empty: no diagnostics")

    trace, _ = run_ds(ds_run, [p("syntax_error.cpp"), "--backend", "gdb"])
    check(trace is not None and "compile_error" in kinds(trace), "gdb syntax error: compile_error")

    trace, _ = run_ds(ds_run, [p("infinite_loop.cpp"), "--backend", "gdb"], steps=100)
    check(trace is not None and ("step_limit" in kinds(trace) or "timeout" in kinds(trace)),
          "gdb infinite loop: budget guard")
    check(trace is not None and len(trace["steps"]) > 0, "gdb infinite loop: partial trace")

    # Both tracers guard recursion at depth 200; GDB steps at ~14 steps/s, so
    # reaching the guard takes ~30 s and this case gets a generous budget.
    trace, _ = run_ds(ds_run, [p("deep_recursion.cpp"), "--backend", "gdb"], timeout=120000)
    check(trace is not None and "runtime_error" in kinds(trace) and "调用深度" in messages(trace),
          "gdb deep recursion: depth guard")
    check(trace is not None and len(trace["steps"]) > 100, "gdb deep recursion: frames traced")

    trace, _ = run_ds(ds_run, [p("huge_vector.cpp"), "--backend", "gdb"])
    check(trace is not None and not kinds(trace), "gdb huge vector: completes")
    big = [o for o in objects(trace) if o.get("truncated")] if trace else []
    check(any(o.get("totalSize") == 5000 for o in big), "gdb huge vector: truncated flag")

    trace, _ = run_ds(ds_run, [p("cyclic_list.cpp"), "--backend", "gdb"])
    check(trace is not None and not kinds(trace), "gdb cyclic list: completes without hanging")
    check(trace is not None and "cycle ok" in trace.get("stdoutFull", ""), "gdb cyclic list: stdout")

    trace, _ = run_ds(ds_run, [p("exception.cpp"), "--backend", "gdb"])
    check(trace is not None and kinds(trace), "gdb exception: reported")


def check_flat_vars(trace, ref_vars, label):
    locals_ = final_locals(trace)
    for name, value in ref_vars.items():
        if name not in locals_:
            continue  # not every global is a traced local (e.g. modules)
        local = locals_[name]
        if isinstance(value, list):
            if not value:
                continue  # empty containers may not be recorded
            target = local.get("refId") or local.get("id")
            obj = find_object(trace, target) if target else None
            if obj is None:
                check(False, "%s: container for %s found" % (label, name))
                continue
            got = [e["value"]["display"] for e in obj["elements"]]
            want = [str(v) for v in value]
            check(got == want, "%s: %s == %s (got %s)" % (label, name, want, got))
        elif isinstance(value, (int, float, bool)):
            check(local.get("display") == str(value),
                  "%s: %s == %s (got %s)" % (label, name, value, local.get("display")))


def known_answer_python(ds_run):
    print("[known-answer python examples]")
    examples = ["list_append.py", "factorial.py", "bst_insert.py", "heap_sort.py"]
    for name in examples:
        path = os.path.join(EXAMPLES, "python", name)
        ref_proc = subprocess.run([sys.executable, os.path.join(HERE, "reference_dump.py"), path],
                                  capture_output=True, cwd=REPO)
        if ref_proc.returncode != 0:
            check(False, "python/%s: reference run failed" % name)
            continue
        ref = json.loads(ref_proc.stdout.decode("utf-8"))
        trace, _ = run_ds(ds_run, [path, "--backend", "python"])
        label = "python/" + name
        check(trace is not None and not kinds(trace), label + ": completes")
        if trace is None:
            continue
        check(trace.get("stdoutFull", "") == ref["stdout"],
              label + ": stdout matches plain CPython")
        check_flat_vars(trace, ref["vars"], label)


CPP_EXPECTED = {
    "recursion.cpp": "factorial(6) = 720\n",
    "vector_growth.cpp": "size = 12\ntotal = 506\n",
    "bst_insert.cpp": "1 3 4 5 7 8 9 \n",
    "list_reverse.cpp": "1 2 3 4 5 \n5 4 3 2 1 \n",
}


def known_answer_cpp(ds_run):
    print("[known-answer cpp examples]")
    for name, expected in CPP_EXPECTED.items():
        path = os.path.join(EXAMPLES, "cpp", name)
        trace, _ = run_ds(ds_run, [path, "--backend", "gdb"])
        label = "gdb/" + name
        check(trace is not None and not kinds(trace), label + ": completes")
        if trace is None:
            continue
        check(trace.get("stdoutFull", "") == expected,
              label + ": stdout == %r (got %r)" % (expected, trace.get("stdoutFull", "")))


def golden_replay(ds_run):
    print("[golden replay]")
    if not os.path.isdir(GOLDEN):
        check(False, "golden dir exists")
        return
    files = [f for f in sorted(os.listdir(GOLDEN)) if f.endswith(".json")]
    check(bool(files), "golden traces recorded")
    for name in files:
        path = os.path.join(GOLDEN, name)
        with open(path, "r", encoding="utf-8") as f:
            recorded = json.load(f)
        trace, _ = run_ds(ds_run, ["--backend", "golden", "--golden", path])
        check(trace is not None, name + ": replay emits JSON")
        if trace is None:
            continue
        check(trace == recorded, name + ": replay identical to recording")
        check(not kinds(trace), name + ": replay clean")


def direct_tracer_missing():
    # ds_run reads the source itself, so the tracer's own missing-script path is
    # only reachable by invoking the tracer directly.
    print("[direct tracer: missing script]")
    tracer = os.path.join(TRACERS, "python_tracer.py")
    proc = subprocess.run(
        [sys.executable, tracer, os.path.join(PROGRAMS, "definitely_missing.py")],
        capture_output=True, cwd=REPO)
    check(proc.returncode == 2, "missing script: exit 2")
    records = []
    for line in proc.stdout.decode("utf-8", "replace").splitlines():
        if line.startswith("@@DS@@ "):
            try:
                records.append(json.loads(line[len("@@DS@@ "):]))
            except ValueError:
                pass
    check(any(r.get("type") == "meta" for r in records), "missing script: meta emitted")
    check(any(r.get("type") == "diagnostic" and "找不到脚本" in r.get("message", "")
              for r in records), "missing script: honest diagnostic")
    check(any(r.get("type") == "end" for r in records), "missing script: end emitted")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ds-run", default=os.path.join(REPO, "build", "gui", "ds_run.exe"))
    args = parser.parse_args()
    ds_run = args.ds_run
    if not os.path.isfile(ds_run):
        print("ds_run not found at %s -- build it first" % ds_run)
        return 2

    have_python = backend_available(ds_run, "python", os.path.join(PROGRAMS, "hello.py"))
    have_gdb = backend_available(ds_run, "gdb", os.path.join(PROGRAMS, "hello.cpp"))
    print("backends: interpreter=yes python=%s gdb=%s" % (have_python, have_gdb))

    boundary_interpreter(ds_run)
    if have_python:
        boundary_python(ds_run)
    else:
        print("[python tracer boundaries] SKIPPED: python toolchain unavailable")
    if have_gdb:
        boundary_gdb(ds_run)
    else:
        print("[gdb boundaries] SKIPPED: g++/gdb toolchain unavailable")

    if have_python:
        known_answer_python(ds_run)
    else:
        print("[known-answer python examples] SKIPPED: python toolchain unavailable")
    if have_gdb:
        known_answer_cpp(ds_run)
    else:
        print("[known-answer cpp examples] SKIPPED: g++/gdb toolchain unavailable")

    golden_replay(ds_run)
    direct_tracer_missing()

    print("tracer: %d checks, %d failures" % (CHECKS, len(FAILURES)))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())