"""ds_run CLI usage / IO error paths and golden byte-replay.

Fast and toolchain-free: every case either rejects bad arguments (exit 2),
prints help (exit 0), or replays a recorded golden trace. No g++/gdb/Python
tracer is required, so this runs anywhere ds_run is built.

Usage: python test_cli_errors.py [--ds-run PATH]
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
PROGRAMS = os.path.join(REPO, "tests", "tracer", "programs")
GOLDEN = os.path.join(REPO, "tests", "golden")

CHECKS = 0
FAILURES = []


def check(ok, label):
    global CHECKS
    CHECKS += 1
    if not ok:
        FAILURES.append(label)
        print("FAIL " + label)


def run(ds_run, args):
    return subprocess.run([ds_run] + args, capture_output=True, cwd=REPO)


def err(proc):
    return proc.stderr.decode("utf-8", "replace")


def jload(proc):
    try:
        return json.loads(proc.stdout.decode("utf-8"))
    except (ValueError, UnicodeDecodeError):
        return None


def kinds(trace):
    return [d["kind"] for d in (trace or {}).get("diagnostics", [])]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ds-run", default=os.path.join(REPO, "build", "gui", "ds_run.exe"))
    args = parser.parse_args()
    ds_run = args.ds_run
    if not os.path.isfile(ds_run):
        print("ds_run not found at %s -- build it first" % ds_run)
        return 2

    hello_py = os.path.join(PROGRAMS, "hello.py")
    empty_cpp = os.path.join(PROGRAMS, "empty.cpp")

    # --- missing option values -------------------------------------------------
    for opt in ("--lang", "--backend", "--golden", "--out", "--steps", "--timeout"):
        p = run(ds_run, [opt])
        check(p.returncode == 2, opt + ": missing value exits 2")
        check("missing value for " + opt in err(p), opt + ": missing value message")

    # --- malformed arguments ----------------------------------------------------
    p = run(ds_run, ["--bogus"])
    check(p.returncode == 2 and "unknown option: --bogus" in err(p), "unknown option rejected")

    p = run(ds_run, ["a.cpp", "b.cpp"])
    check(p.returncode == 2 and "unexpected argument: b.cpp" in err(p), "extra positional rejected")

    p = run(ds_run, ["--backend", "bogus"])
    check(p.returncode == 2 and "unknown backend: bogus" in err(p), "unknown backend rejected")

    p = run(ds_run, ["--backend", "golden"])
    check(p.returncode == 2 and "golden backend needs --golden" in err(p), "golden without --golden")

    p = run(ds_run, [])
    check(p.returncode == 2 and "usage:" in err(p), "no source prints usage")

    p = run(ds_run, ["--backend", "interpreter"])
    check(p.returncode == 2 and "usage:" in err(p), "backend without source prints usage")

    # --- IO errors ---------------------------------------------------------------
    p = run(ds_run, ["Z:/definitely/missing.cpp", "--backend", "interpreter"])
    check(p.returncode == 2 and "cannot read source file" in err(p), "unreadable source rejected")

    p = run(ds_run, [empty_cpp, "--backend", "interpreter", "--out", "Z:/no/such/dir/out.json"])
    check(p.returncode == 2 and "cannot write output file" in err(p), "unwritable --out rejected")

    # --- budget validation (strict, no silent fallback) ---------------------------
    for val in ("abc", "-1", "0", "2OOO"):
        p = run(ds_run, [empty_cpp, "--steps", val])
        check(p.returncode == 2 and ("invalid value for --steps: " + val) in err(p),
              "--steps %s rejected" % val)
    for val in ("abc", "0"):
        p = run(ds_run, [empty_cpp, "--timeout", val])
        check(p.returncode == 2 and ("invalid value for --timeout: " + val) in err(p),
              "--timeout %s rejected" % val)

    # --- help ----------------------------------------------------------------------
    for flag in ("--help", "-h"):
        p = run(ds_run, [flag])
        check(p.returncode == 0 and "usage:" in err(p), flag + ": exit 0 with usage")

    # --- language inference and explicit override -----------------------------------
    # The trace's language field reflects the backend, so the .py -> python
    # inference is observed through the interpreter refusing python, while an
    # explicit --lang cpp makes the same interpreter engage instead.
    p = run(ds_run, [hello_py, "--backend", "interpreter"])
    t = jload(p)
    check(t is not None and "backend_unavailable" in kinds(t),
          ".py infers python: interpreter honestly unavailable")

    p = run(ds_run, [hello_py, "--lang", "cpp", "--backend", "interpreter"])
    t = jload(p)
    check(p.returncode in (0, 1) and t is not None, "--lang override: no crash, emits JSON")
    check(t is not None and "backend_unavailable" not in kinds(t),
          "--lang cpp overrides extension: interpreter engages")

    # --- golden byte-replay (second guard beyond the tracer driver) -------------------
    # Compared through --out (binary, LF) rather than stdout: Windows stdout is
    # text-mode and would translate newlines to CRLF, masking true byte equality.
    if os.path.isdir(GOLDEN):
        with tempfile.TemporaryDirectory() as td:
            for name in sorted(f for f in os.listdir(GOLDEN) if f.endswith(".json")):
                path = os.path.join(GOLDEN, name)
                with open(path, "rb") as f:
                    recorded = f.read()
                outp = os.path.join(td, "replay.json")
                p = run(ds_run, ["--backend", "golden", "--golden", path, "--out", outp])
                check(p.returncode == 0, name + ": golden replay exit 0")
                with open(outp, "rb") as f:
                    got = f.read()
                check(got == recorded, name + ": golden replay byte-identical")
    else:
        check(False, "golden dir exists")

    print("cli: %d checks, %d failures" % (CHECKS, len(FAILURES)))
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())