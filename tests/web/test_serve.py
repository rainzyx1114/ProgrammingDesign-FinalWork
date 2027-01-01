#!/usr/bin/env python3
"""Robustness driver for web/serve.py: static containment, request validation,
caps, clamps, real runs, concurrency and temp-dir cleanup.

usage: python tests/web/test_serve.py [--ds-run path/to/ds_run]
Real-run checks are skipped (and said so) when the ds_run binary is missing.
"""
import argparse
import base64
import glob
import http.client
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import quote

REPO = Path(__file__).resolve().parents[2]
CHECKS = 0
FAILURES = 0


def check(cond, msg):
    global CHECKS, FAILURES
    CHECKS += 1
    if not cond:
        FAILURES += 1
        print(f"FAIL: {msg}")


class Server:
    def __init__(self, ds_run, ds_probe=None, extra_env=None):
        # Private temp dir so the dsweb-* cleanup assertion is isolated from any
        # other serve.py instance running concurrently (e.g. ctest + a manual rerun).
        self.tmp = tempfile.mkdtemp(prefix="dsweb-iso-")
        env = dict(os.environ, TMPDIR=self.tmp, TEMP=self.tmp, TMP=self.tmp)
        if extra_env:
            env.update(extra_env)
        argv = [sys.executable, str(REPO / "web" / "serve.py"), "--port", "0", "--ds-run", str(ds_run)]
        if ds_probe is not None:
            argv += ["--ds-probe", str(ds_probe)]
        self.proc = subprocess.Popen(
            argv,
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, encoding="utf-8",
            env=env,
        )
        self.port = None
        for _ in range(50):
            line = self.proc.stderr.readline()
            if not line:
                break
            m = re.search(r"listening on 127\.0\.0\.1:(\d+)", line)
            if m:
                self.port = int(m.group(1))
                break
        if self.port is None:
            self.stop()
            raise RuntimeError("server did not announce a port")
        # Drain further log lines so the pipe never fills.
        self.drain = threading.Thread(target=self._drain, daemon=True)
        self.drain.start()

    def _drain(self):
        try:
            for _ in self.proc.stderr:
                pass
        except ValueError:
            pass

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=5)
        shutil.rmtree(self.tmp, ignore_errors=True)


def request(port, method, path, body=None, headers=None):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=90)
    try:
        conn.request(method, path, body=body, headers=headers or {})
        res = conn.getresponse()
        return res.status, res.read(), dict(res.getheaders())
    finally:
        conn.close()


def post_run(port, obj):
    body = json.dumps(obj).encode("utf-8")
    return request(port, "POST", "/api/run", body, {"Content-Type": "application/json"})


CPP_HELLO = "int main(){int x=1;return 0;}"


def post_json(port, path, obj):
    body = json.dumps(obj).encode("utf-8")
    return request(port, "POST", path, body, {"Content-Type": "application/json"})


def kb_read(port, rel):
    return request(port, "GET", "/api/kb/read?rel=" + quote(rel))


# A fake DeepSeek upstream so the AI proxy can be exercised without a real key or
# network. Behaviour is chosen by the first message content; the Authorization
# header is recorded so the test can prove the server forwards the key server-side
# while never echoing it back to the browser.
FAKE_KEY = "test-key-do-not-commit-123"
FAKE_AUTH = {"seen": None}


class FakeAI(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(n)
        FAKE_AUTH["seen"] = self.headers.get("Authorization")
        try:
            mode = json.loads(raw)["messages"][0]["content"]
        except (ValueError, KeyError, IndexError, TypeError):
            mode = "ok"
        if mode == "reset":
            self.connection.close()
            return
        if mode == "hang":
            time.sleep(8)
        if mode == "bad":
            self._send(500, {"error": "upstream failure"})
            return
        if mode == "garbage":
            body = b"this is not json"
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        self._send(200, {"choices": [{"message": {"content": "离线回复"}}], "model": "fake-model"})

    def _send(self, code, obj):
        body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


def start_fake_ai():
    srv = ThreadingHTTPServer(("127.0.0.1", 0), FakeAI)
    srv.daemon_threads = True
    t = threading.Thread(target=srv.serve_forever, daemon=True)
    t.start()
    return srv, srv.server_address[1]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ds-run", default=str(REPO / "build" / "gui" /
                                          ("ds_run.exe" if os.name == "nt" else "ds_run")))
    ap.add_argument("--ds-probe", default=str(REPO / "build" / "gui" /
                                            ("ds_probe.exe" if os.name == "nt" else "ds_probe")))
    args = ap.parse_args()
    ds_run = Path(args.ds_run)
    ds_probe = Path(args.ds_probe)
    have_ds_run = ds_run.is_file()
    have_ds_probe = ds_probe.is_file()

    server = Server(ds_run, ds_probe=ds_probe)
    port = server.port
    try:
        # --- health + static ------------------------------------------------
        status, data, headers = request(port, "GET", "/api/health")
        health = json.loads(data)
        check(status == 200 and health.get("ok") is True, "health ok")
        check(health.get("dsRunAvailable") == have_ds_run, "health dsRunAvailable matches reality")
        check("Access-Control-Allow-Origin" not in headers, "no CORS headers (same-origin only)")

        status, data, _ = request(port, "GET", "/")
        check(status == 200 and "数据结构可视化".encode("utf-8") in data, "index served")
        status, data, headers = request(port, "GET", "/js/model.js")
        check(status == 200 and "javascript" in headers.get("Content-Type", ""), "js mime")

        # http.client sends the path verbatim, so these really hit the server.
        status, _, _ = request(port, "GET", "/../CMakeLists.txt")
        check(status == 404, "dot-dot traversal blocked")
        status, _, _ = request(port, "GET", "/%2e%2e/serve.py")
        check(status == 404, "encoded traversal blocked")
        status, _, _ = request(port, "GET", "/js/..%2f..%2fCMakeLists.txt")
        check(status == 404, "encoded slash traversal blocked")
        status, _, _ = request(port, "GET", "/js/")
        check(status == 404, "no directory listing")
        status, data, _ = request(port, "GET", "/nope.txt")
        check(status == 404 and b"error" in data, "unknown file 404 JSON")

        # --- validation ------------------------------------------------------
        status, _, _ = request(port, "POST", "/api/run", b"{not json",
                               {"Content-Type": "application/json"})
        check(status == 400, "malformed JSON 400")
        check(post_run(port, [1, 2])[0] == 400, "non-object body 400")
        check(post_run(port, {"language": "cpp"})[0] == 400, "missing source 400")
        check(post_run(port, {"source": "  ", "language": "cpp"})[0] == 400, "blank source 400")
        check(post_run(port, {"source": CPP_HELLO, "language": "ruby"})[0] == 400, "bad language 400")
        check(post_run(port, {"source": CPP_HELLO, "language": "cpp", "backend": "golden"})[0] == 400,
              "golden backend rejected (no client-controlled paths)")
        check(post_run(port, {"source": CPP_HELLO, "language": "cpp", "backend": "nonsense"})[0] == 400,
              "bad backend 400")
        check(post_run(port, {"source": CPP_HELLO, "language": "cpp", "steps": "abc"})[0] == 400,
              "non-integer steps 400")
        check(post_run(port, {"source": CPP_HELLO, "language": "cpp", "timeout": True})[0] == 400,
              "boolean timeout 400")

        # Header-cap path: the server must reject before reading the body.
        status, _, _ = request(port, "POST", "/api/run", b"x",
                               {"Content-Type": "application/json", "Content-Length": str(300 * 1024)})
        check(status == 413, "oversized Content-Length 413")

        status, _, _ = request(port, "GET", "/api/run")
        check(status == 404, "GET on run endpoint 404")
        status, _, _ = request(port, "POST", "/api/health", b"{}")
        check(status == 404, "POST on health endpoint 404")

        # --- real runs ---------------------------------------------------------
        if not have_ds_run:
            print(f"note: ds_run missing at {ds_run}; real-run checks skipped")
        else:
            before = set(glob.glob(os.path.join(server.tmp, "dsweb-*")))
            # Watch the isolated temp dir so the cleanup assertion is not vacuous:
            # serve.py must actually create its run dirs here (env honoured).
            saw = {"seen": False, "stop": False}

            def watch():
                while not saw["stop"]:
                    if glob.glob(os.path.join(server.tmp, "dsweb-*")):
                        saw["seen"] = True
                    time.sleep(0.02)

            watcher = threading.Thread(target=watch, daemon=True)
            watcher.start()
            status, data, _ = post_run(port, {"source": CPP_HELLO, "language": "cpp",
                                              "backend": "interpreter"})
            body = json.loads(data)
            check(status == 200 and body.get("exitCode") == 0, "interpreter run exit 0")
            check(len(body.get("trace", {}).get("steps", [])) > 0, "interpreter run has steps")

            status, data, _ = post_run(port, {"source": CPP_HELLO, "language": "cpp",
                                              "backend": "interpreter", "steps": 999999,
                                              "timeout": 999999})
            check(status == 200, "out-of-range steps/timeout clamped, run succeeds")

            status, data, _ = post_run(port, {"source": "x = [1, 2]\nx.append(3)\n",
                                              "language": "python", "backend": "python"})
            body = json.loads(data)
            check(status == 200 and len(body.get("trace", {}).get("steps", [])) > 0,
                  "python tracer run has steps")

            status, data, _ = post_run(port, {"source": "int main(){ @@@ }",
                                              "language": "cpp", "backend": "interpreter"})
            body = json.loads(data)
            diags = body.get("trace", {}).get("diagnostics", [])
            check(status == 200 and body.get("exitCode") == 1 and
                  any(d.get("kind") == "compile_error" for d in diags),
                  "compile error surfaces as diagnostic, not a crash")

            results = []

            def worker():
                s, d, _ = post_run(port, {"source": CPP_HELLO, "language": "cpp",
                                          "backend": "interpreter"})
                results.append(s)

            threads = [threading.Thread(target=worker) for _ in range(2)]
            for t in threads:
                t.start()
            for t in threads:
                t.join(timeout=120)
            check(all(s in (200, 503) for s in results) and 200 in results,
                  f"concurrent runs serialized or honestly busy: {results}")

            saw["stop"] = True
            watcher.join(timeout=5)
            after = set(glob.glob(os.path.join(server.tmp, "dsweb-*")))
            check(saw["seen"], "serve.py created run dirs in the isolated temp dir")
            check(after == before, "run temp dirs cleaned up")

        # --- health extended fields + probe/config masking ---------------------
        status, data, _ = request(port, "GET", "/api/health")
        health = json.loads(data)
        check(health.get("version") == 2, "health reports contract version 2")
        check(isinstance(health.get("hasKey"), bool), "health hasKey is a boolean")
        check(health.get("dsProbeAvailable") == have_ds_probe, "health dsProbeAvailable matches reality")
        check(isinstance(health.get("ai"), dict) and "endpoint" in health["ai"] and "model" in health["ai"],
              "health exposes ai endpoint/model (not the key)")
        check(b"apiKey" not in data, "health never contains an apiKey field")

        if not have_ds_probe:
            print(f"note: ds_probe missing at {ds_probe}; probe/config checks skipped")
        else:
            status, data, _ = request(port, "GET", "/api/probe")
            probe = json.loads(data)
            check(status == 200 and "availability" in probe and "toolchain" in probe,
                  "probe returns availability + toolchain")
            check(probe.get("ai", {}).get("hasKey") is False or "apiKey" not in data,
                  "probe ai block is masked")
            check(b"apiKey" not in data, "probe never contains an apiKey field")
            status, data, _ = request(port, "GET", "/api/config")
            check(status == 200 and b"apiKey" not in data, "config GET masked (no apiKey)")
            # health availability is populated from the probe cache
            status, data, _ = request(port, "GET", "/api/health")
            check(json.loads(data).get("availability") is not None, "health availability cached after probe")

        # --- knowledgebook read + containment ----------------------------------
        status, data, _ = request(port, "GET", "/api/kb/list")
        kb = json.loads(data)
        check(status == 200 and isinstance(kb.get("files"), list) and isinstance(kb.get("images"), list),
              "kb list returns files + images")
        check(isinstance(kb.get("dirs"), list) and
              all(d.startswith(("KnowledgeBase/", "ErrorNotebook/")) for d in kb["dirs"]),
              "kb list returns category dirs (empty categories visible)")
        check(all(f["relPath"].rsplit("/", 1)[0] in kb["dirs"]
                  for f in kb["files"] if f["relPath"].count("/") > 1),
              "kb list dirs cover every entry folder")
        check(all(f["relPath"].startswith(("KnowledgeBase/", "ErrorNotebook/")) for f in kb["files"]),
              "kb list only exposes the two subroots")
        if kb["files"]:
            rel0 = kb["files"][0]["relPath"]
            status, data, _ = kb_read(port, rel0)
            check(status == 200 and json.loads(data).get("relPath") == rel0, "kb read returns the file")
        status, _, _ = kb_read(port, "KnowledgeBase/../../CMakeLists.txt")
        check(status == 404, "kb read traversal blocked")
        status, _, _ = kb_read(port, "Other/secret.md")
        check(status == 404, "kb read outside subroots blocked")

        # --- knowledgebook CRUD cycle (isolated, always cleaned) ---------------
        cat = "KnowledgeBase/__ctestkb__"
        cat2 = "KnowledgeBase/__ctestkb2__"
        item = cat + "/01-测试.md"
        item2 = cat + "/02-二.md"
        moved = cat2 + "/01-测试.md"
        moved2 = cat2 + "/02-二.md"
        renamed = cat2 + "/01-改名.md"
        png_b64 = base64.b64encode(base64.b64decode(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+M8AAAMBAQDJ/pLvAAAAAElFTkSuQmCC"
        )).decode()
        try:
            check(post_json(port, "/api/kb/create-category", {"relPath": cat})[0] == 200, "create category")
            check(post_json(port, "/api/kb/create-category", {"relPath": cat})[0] == 409, "duplicate category 409")
            check(post_json(port, "/api/kb/create-item", {"relPath": item, "text": "# 测试\n\n![pic](pic.png)\n"})[0] == 200,
                  "create item with CJK name")
            check(post_json(port, "/api/kb/create-item", {"relPath": item, "text": "x"})[0] == 409, "duplicate item 409")
            check(post_json(port, "/api/kb/save", {"relPath": item, "text": "# 测试2\n\n![pic](pic.png)\n"})[0] == 200,
                  "save existing item")
            check(post_json(port, "/api/kb/save", {"relPath": cat + "/missing.md", "text": "x"})[0] == 404,
                  "save missing item 404")
            check(post_json(port, "/api/kb/save", {"relPath": cat + "/x.txt", "text": "x"})[0] == 400,
                  "save non-md 400")
            check(post_json(port, "/api/kb/create-item", {"relPath": "KnowledgeBase/../../evil.md", "text": "x"})[0] == 400,
                  "create traversal 400")
            check(post_json(port, "/api/kb/create-item", {"relPath": "Other/x.md", "text": "x"})[0] == 400,
                  "create outside subroot 400")
            check(post_json(port, "/api/kb/insert-image",
                            {"relPath": cat, "name": "pic.png", "dataBase64": png_b64})[0] == 200, "insert image")
            check(post_json(port, "/api/kb/create-category", {"relPath": cat2})[0] == 200, "create second category")
            check(post_json(port, "/api/kb/move", {"oldRel": item, "newRel": moved})[0] == 200, "move item across folders")
            status, data, _ = kb_read(port, moved)
            check(status == 200 and "![pic](pic.png)" in json.loads(data)["text"], "moved item keeps image ref")
            # image dedup + rewrite on a second move into a folder that already has pic.png
            check(post_json(port, "/api/kb/insert-image",
                            {"relPath": cat2, "name": "pic.png", "dataBase64": png_b64})[0] == 200, "insert dest pic")
            check(post_json(port, "/api/kb/create-item", {"relPath": item2, "text": "![p](pic.png)\n"})[0] == 200,
                  "create second item")
            check(post_json(port, "/api/kb/insert-image",
                            {"relPath": cat, "name": "pic.png", "dataBase64": png_b64})[0] == 200, "insert src pic")
            check(post_json(port, "/api/kb/move", {"oldRel": item2, "newRel": moved2})[0] == 200, "move second item")
            status, data, _ = kb_read(port, moved2)
            check(status == 200 and json.loads(data)["text"] == "![p](pic_1.png)\n",
                  "move dedups image name and rewrites the markdown reference")
            status, data, _ = post_json(port, "/api/kb/clean-images", {"relPath": cat2, "dryRun": True})
            check(status == 200 and json.loads(data).get("unreferenced") == [], "clean dry-run sees all images referenced")
            check(post_json(port, "/api/kb/rename", {"oldRel": moved, "newRel": renamed})[0] == 200, "rename item")
            check(post_json(port, "/api/kb/rename", {"oldRel": moved2, "newRel": cat + "/02-二.md"})[0] == 400,
                  "rename across parents rejected")
            check(post_json(port, "/api/kb/move", {"oldRel": moved2, "newRel": "ErrorNotebook/Cpp/02-二.md"})[0] == 400,
                  "move across subroots rejected")
            check(post_json(port, "/api/kb/delete", {"relPath": "KnowledgeBase"})[0] == 400, "delete root folder rejected")
            # clean-images actually removes an unreferenced image
            check(post_json(port, "/api/kb/insert-image",
                            {"relPath": cat2, "name": "orphan.png", "dataBase64": png_b64})[0] == 200, "insert orphan image")
            status, data, _ = post_json(port, "/api/kb/clean-images", {"relPath": cat2, "dryRun": True})
            check(json.loads(data).get("unreferenced") == ["orphan.png"], "clean dry-run lists the orphan")
            status, data, _ = post_json(port, "/api/kb/clean-images", {"relPath": cat2})
            check(json.loads(data).get("removed") == ["orphan.png"], "clean removes the orphan")
        finally:
            post_json(port, "/api/kb/delete", {"relPath": cat})
            post_json(port, "/api/kb/delete", {"relPath": cat2})
        status, _, _ = kb_read(port, renamed)
        check(status == 404, "deleted item is gone")
        check(not (REPO / "knowledgebook" / cat).exists() and not (REPO / "knowledgebook" / cat2).exists(),
              "test categories cleaned up, real knowledgebook untouched")

        # --- knowledgebook caps + image validation -----------------------------
        # The 256 KB body cap is the real gate (it sits below the per-file caps), so
        # claim a large Content-Length with a tiny body to exercise it without the
        # Windows connection-abort that sending a genuinely huge body would cause.
        big_hdr = {"Content-Type": "application/json", "Content-Length": str(300 * 1024)}
        check(request(port, "POST", "/api/kb/save", b"{}", big_hdr)[0] == 413, "oversized kb save body 413")
        check(request(port, "POST", "/api/kb/insert-image", b"{}", big_hdr)[0] == 413, "oversized image body 413")
        check(post_json(port, "/api/kb/insert-image",
                        {"relPath": "KnowledgeBase", "name": "x.png", "dataBase64": "!!!"})[0] == 400,
              "invalid base64 400")
        check(post_json(port, "/api/kb/insert-image",
                        {"relPath": "KnowledgeBase", "name": "x.exe", "dataBase64": png_b64})[0] == 400,
              "bad image extension 400")
        check(post_json(port, "/api/kb/insert-image",
                        {"relPath": "KnowledgeBase", "name": "../x.png", "dataBase64": png_b64})[0] == 400,
              "image name with separator 400")

        # --- examples ----------------------------------------------------------
        status, data, _ = request(port, "GET", "/api/examples")
        ex = json.loads(data)
        check(status == 200 and isinstance(ex.get("files"), list), "examples list")
        if ex["files"]:
            status, data, _ = request(port, "GET", "/api/example?rel=" + quote(ex["files"][0]["relPath"]))
            check(status == 200 and "text" in json.loads(data), "example read")
        status, _, _ = request(port, "GET", "/api/example?rel=" + quote("../CMakeLists.txt"))
        check(status == 404, "example traversal blocked")

        # --- config save (backup/restore so the repo is never polluted) ---------
        if have_ds_probe:
            cfg_path = REPO / "config.local.json"
            backup = cfg_path.read_bytes() if cfg_path.exists() else None
            try:
                status, data, _ = post_json(port, "/api/config", {"apiModel": "parity-test-model"})
                saved = json.loads(data)
                check(status == 200 and saved.get("ai", {}).get("model") == "parity-test-model",
                      "config save persists the model")
                check(b"apiKey" not in data and b"parity-test-model" in data, "config save response masked")
                check(post_json(port, "/api/config", {"apiModel": 5})[0] == 400, "config non-string field 400")
            finally:
                if backup is None:
                    cfg_path.unlink(missing_ok=True)
                else:
                    cfg_path.write_bytes(backup)

        # --- AI: honest no-key + validation ------------------------------------
        status, data, _ = request(port, "GET", "/api/health")
        if json.loads(data).get("hasKey") is False:
            status, data, _ = post_json(port, "/api/ai", {"jobId": "j1", "messages": [{"role": "user", "content": "hi"}]})
            check(status == 503 and "离线".encode("utf-8") in data, "ai without key is honest 503")
        else:
            print("note: a real API key is configured; no-key 503 check skipped")
        check(post_json(port, "/api/ai", {"jobId": "bad job!", "messages": [{"role": "user", "content": "x"}]})[0] == 400,
              "ai invalid jobId 400")
        check(post_json(port, "/api/ai", {"jobId": "j", "messages": []})[0] == 400, "ai empty messages 400")
        check(post_json(port, "/api/ai", {"jobId": "j", "messages": [{"role": "user"}]})[0] == 400,
              "ai message missing content 400")
        check(post_json(port, "/api/ai/cancel", {"jobId": "nonexistent"})[0] == 200, "cancel unknown job is a no-op")

        # --- AI proxy against a fake upstream (server holds the key) ------------
        fake_srv, fake_port = start_fake_ai()
        ai_server = Server(ds_run, ds_probe=ds_probe, extra_env={
            "DS_API_KEY": FAKE_KEY, "DS_API_ENDPOINT": f"http://127.0.0.1:{fake_port}/"})
        aport = ai_server.port
        try:
            status, data, _ = post_json(aport, "/api/ai", {"jobId": "ok1", "messages": [{"role": "user", "content": "ok"}]})
            body = json.loads(data)
            check(status == 200 and body.get("content") == "离线回复", "ai proxy forwards and returns content")
            check(FAKE_AUTH["seen"] == "Bearer " + FAKE_KEY, "server forwarded the key to upstream")
            check(FAKE_KEY.encode() not in data, "ai response never echoes the key")
            check(post_json(aport, "/api/ai", {"jobId": "bad1", "messages": [{"role": "user", "content": "bad"}]})[0] == 502,
                  "ai upstream error surfaces as 502")
            check(post_json(aport, "/api/ai", {"jobId": "g1", "messages": [{"role": "user", "content": "garbage"}]})[0] == 502,
                  "ai unparseable upstream surfaces as 502")
            check(post_json(aport, "/api/ai", {"jobId": "r1", "messages": [{"role": "user", "content": "reset"}]})[0] == 504,
                  "ai dropped connection surfaces as 504")
            # real cancel: start a hanging request, cancel it, expect {cancelled:true}
            result = {}

            def hang():
                s, d, _ = post_json(aport, "/api/ai", {"jobId": "hang1", "messages": [{"role": "user", "content": "hang"}]})
                result["s"], result["d"] = s, json.loads(d)

            t = threading.Thread(target=hang)
            t.start()
            time.sleep(0.5)
            status, data, _ = post_json(aport, "/api/ai/cancel", {"jobId": "hang1"})
            check(status == 200 and json.loads(data).get("cancelled") is True, "cancel reports the live job")
            t.join(timeout=15)
            check(result.get("s") == 200 and result.get("d", {}).get("cancelled") is True,
                  "cancelled ai request returns {cancelled:true}")
            if have_ds_probe:
                status, data, _ = request(aport, "GET", "/api/config")
                cfg = json.loads(data)
                check(status == 200 and cfg.get("ai", {}).get("hasKey") is True and FAKE_KEY.encode() not in data,
                      "config GET on a keyed server shows hasKey but never the key")
        finally:
            ai_server.stop()
            fake_srv.shutdown()
            fake_srv.server_close()

        # --- missing ds_run instance -------------------------------------------
        missing = Server(REPO / "build" / "gui" / "definitely_missing_ds_run.exe")
        try:
            status, data, _ = request(missing.port, "GET", "/api/health")
            check(status == 200 and json.loads(data).get("dsRunAvailable") is False,
                  "missing ds_run reported honestly")
            status, data, _ = post_run(missing.port, {"source": CPP_HELLO, "language": "cpp"})
            check(status == 500 and b"build it first" in data, "missing ds_run run 500 with guidance")
            status, data, _ = request(missing.port, "GET", "/")
            check(status == 200, "static viewing works without ds_run")
        finally:
            missing.stop()
    finally:
        server.stop()

    print(f"web_server: {CHECKS} checks, {FAILURES} failures")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    sys.exit(main())