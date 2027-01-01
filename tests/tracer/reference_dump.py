"""Known-answer reference: execute an example with plain CPython (no tracing)
and dump its stdout plus its flat global variables as JSON. The tracer test
driver compares this against the final trace step, so the visualization is
checked against what the program actually computes, not against itself.

Usage: python reference_dump.py <script.py>
"""

import io
import json
import sys


def flat(value):
    if isinstance(value, (int, float, bool, str)) or value is None:
        return value
    if isinstance(value, (list, tuple)):
        items = [flat(v) for v in value]
        return items if all(not isinstance(v, (list, tuple, dict)) for v in items) else None
    if isinstance(value, dict):
        out = {}
        for k, v in value.items():
            if not isinstance(k, str):
                return None
            fv = flat(v)
            if isinstance(fv, (list, tuple, dict)):
                return None
            out[k] = fv
        return out
    return None


def main():
    path = sys.argv[1]
    with open(path, "r", encoding="utf-8") as f:
        source = f.read()
    namespace = {"__name__": "__main__", "__file__": path}
    captured = io.StringIO()
    real_stdout = sys.stdout
    sys.stdout = captured
    try:
        exec(compile(source, path, "exec"), namespace)
    finally:
        sys.stdout = real_stdout
    variables = {}
    for name, value in namespace.items():
        if name.startswith("__"):
            continue
        fv = flat(value)
        if fv is not None or value is None:
            variables[name] = fv
    json.dump({"stdout": captured.getvalue(), "vars": variables}, sys.stdout, ensure_ascii=False)


if __name__ == "__main__":
    main()