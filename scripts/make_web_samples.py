#!/usr/bin/env python3
"""Record real ds_run traces into web/js/samples/*.js for the offline viewer.

Every sample is a genuine run (interpreter / Python tracer / GDB), never a
hand-written trace. tests/golden/ is deliberately untouched.

usage: python scripts/make_web_samples.py [--ds-run path/to/ds_run]
The GDB sample needs g++/gdb on PATH (e.g. msys64 ucrt64/bin).
"""
import argparse
import json
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SAMPLES = [
    ("simple_cpp", "C++ · 数组与循环（内置解释器）", "examples/cpp/simple.cpp", "interpreter", "cpp"),
    ("list_append_py", "Python · list.append（tracer）", "examples/python/list_append.py", "python", "python"),
    ("bst_insert_cpp", "C++ · 二叉搜索树插入（GDB）", "examples/cpp/bst_insert.cpp", "gdb", "cpp"),
]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ds-run", default=str(REPO / "build" / "gui" / "ds_run.exe"))
    args = ap.parse_args()

    out_dir = REPO / "web" / "js" / "samples"
    out_dir.mkdir(parents=True, exist_ok=True)
    for name, label, src, backend, lang in SAMPLES:
        source_path = REPO / src
        proc = subprocess.run(
            [args.ds_run, str(source_path), "--backend", backend, "--lang", lang],
            capture_output=True,
        )
        if proc.returncode != 0:
            print(f"{name}: ds_run exit {proc.returncode}\n{proc.stderr.decode('utf-8', 'replace')}",
                  file=sys.stderr)
            return 1
        trace = json.loads(proc.stdout.decode("utf-8"))
        if not trace.get("steps"):
            print(f"{name}: trace has no steps", file=sys.stderr)
            return 1
        payload = {
            "name": label,
            "language": lang,
            "source": source_path.read_text(encoding="utf-8"),
            "trace": trace,
        }
        # "</" inside a classic script would close the <script> tag early.
        body = json.dumps(payload, ensure_ascii=False).replace("</", "<\\/")
        js = ("// Recorded from a real ds_run run; regenerate with scripts/make_web_samples.py.\n"
              f"window.DS_SAMPLES.push({body});\n")
        (out_dir / f"{name}.js").write_text(js, encoding="utf-8")
        print(f"{name}: {len(trace['steps'])} steps, backend={trace.get('backend')}, "
              f"diagnostics={len(trace.get('diagnostics', []))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())