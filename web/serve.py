#!/usr/bin/env python3
"""Optional local server for the web app: static files + live runs + full Qt-parity
backend (knowledgebook CRUD, server-side AI proxy, toolchain config/probe).

Binds 127.0.0.1 ONLY. User code runs with the current user's privileges via
ds_run -- there is NO sandbox; do not run untrusted code. The static viewer
(web/index.html opened via file://) never talks to this server and honestly
disables every write/network feature.

The API key lives only here (config.local.json / env DS_API_KEY) and is forwarded
to DeepSeek server-side; it is NEVER sent to the browser. /api/config and
/api/probe return hasKey, not the key.

usage: python web/serve.py [--port 8765] [--ds-run path] [--ds-probe path]
--port 0 picks an ephemeral port and prints "listening on 127.0.0.1:PORT" to
stderr so test drivers can discover it.
"""
import argparse
import base64
import binascii
import http.client
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from datetime import date
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote, urlsplit

REPO = Path(__file__).resolve().parents[1]
WEB_ROOT = REPO / "web"
KB_ROOT = REPO / "knowledgebook"
EXAMPLES_ROOT = REPO / "examples"
KB_SUBROOTS = ("KnowledgeBase", "ErrorNotebook")
MAX_BODY = 256 * 1024
MAX_KB_FILE = 1024 * 1024          # 1 MB per markdown file
MAX_KB_LIST = 8 * 1024 * 1024      # 8 MB total for /api/kb/list
MAX_IMAGE = 4 * 1024 * 1024        # 4 MB per uploaded image
IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".gif"}
LANGUAGES = {"cpp", "python"}
BACKENDS = {"auto", "gdb", "python", "interpreter"}  # golden excluded: no client-controlled paths
MIME = {
    ".html": "text/html; charset=utf-8",
    ".css": "text/css; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".json": "application/json; charset=utf-8",
    ".png": "image/png",
    ".jpg": "image/jpeg",
    ".jpeg": "image/jpeg",
    ".bmp": "image/bmp",
    ".gif": "image/gif",
    ".svg": "image/svg+xml",
    ".ico": "image/x-icon",
    ".txt": "text/plain; charset=utf-8",
}
RUN_LOCK = threading.Semaphore(1)
KB_LOCK = threading.Lock()         # serializes knowledgebook writes
CONFIG_LOCK = threading.Lock()     # serializes config.local.json writes
AI_LOCK = threading.Lock()
AI_JOBS = {}                       # jobId -> {"conn":..., "cancel":Event}
PROBE_CACHE = {"data": None, "at": 0.0}

IMAGE_RE = re.compile(r"!\[([^\]]*)\]\(([^)]+)\)")
# QRegularExpression UCP is OFF: \s is ASCII only (mirrors notebook_index.cpp).
FM_LINE = re.compile(r"^(错误类型|关联知识点|创建时间)[\t\n\v\f\r ]*[:：][\t\n\v\f\r ]*([^\n]*)$")


# --- knowledgebook front matter (mirrors notebook_index.cpp) ------------------
def split_links(raw):
    out = []
    for p in re.split(r"[,，]", raw):
        t = p.strip()
        if t and t != "/":
            out.append(t)
    return out


def front_matter(text):
    normalized = text.replace("\r\n", "\n")
    fields, body = {}, normalized
    if not normalized.startswith("---\n"):
        return fields, body
    end = normalized.find("\n---\n", 4)
    if end < 0:
        return fields, body
    rest = normalized[end + 5:]
    if rest.startswith("\n"):
        rest = rest[1:]
    body = rest
    for line in normalized[4:end].split("\n"):
        m = FM_LINE.match(line.strip())
        if m:
            fields[m.group(1)] = m.group(2).strip()
    return fields, body


def compose_front_matter(error_type, links, created, body):
    return ("---\n"
            + "错误类型：" + (error_type if error_type else "/") + "\n"
            + "关联知识点：" + (", ".join(links) if links else "/") + "\n"
            + "创建时间：" + created + "\n"
            + "---\n\n" + body)


def img_basename(target):
    parts = re.split(r"[\\/]", target)
    return parts[-1]


def safe_kb_rel(rel):
    """Validate a client-supplied KB relative path; return an absolute Path inside
    KB_ROOT/{KnowledgeBase,ErrorNotebook} or None. Rejects traversal, absolute
    paths, encoded separators and symlink escapes."""
    if not isinstance(rel, str) or not rel:
        return None
    rel = rel.replace("\\", "/")
    if rel.startswith("/") or ":" in rel.split("/")[0]:
        return None
    parts = rel.split("/")
    if any(p in ("", ".", "..") for p in parts):
        return None
    if parts[0] not in KB_SUBROOTS:
        return None
    target = (KB_ROOT / rel).resolve()
    root = KB_ROOT.resolve()
    try:
        if os.path.commonpath([str(root), str(target)]) != str(root):
            return None
    except ValueError:
        return None
    return target


def safe_example_rel(rel):
    if not isinstance(rel, str) or not rel:
        return None
    rel = rel.replace("\\", "/")
    if rel.startswith("/") or ".." in rel.split("/"):
        return None
    target = (EXAMPLES_ROOT / rel).resolve()
    root = EXAMPLES_ROOT.resolve()
    try:
        if os.path.commonpath([str(root), str(target)]) != str(root):
            return None
    except ValueError:
        return None
    return target


def read_ai_config():
    """Server-side only. Mirrors ToolchainConfig::load AI fields: config.local.json
    then env overrides. Returns (key, endpoint, model). The key never leaves here."""
    key, endpoint, model = "", "https://api.deepseek.com/v1/chat/completions", "deepseek-chat"
    cfg_path = REPO / "config.local.json"
    try:
        j = json.loads(cfg_path.read_text(encoding="utf-8"))
        if isinstance(j, dict):
            key = j.get("apiKey", "") or ""
            endpoint = j.get("apiEndpoint", endpoint) or endpoint
            model = j.get("apiModel", model) or model
    except (OSError, ValueError):
        pass
    key = os.environ.get("DS_API_KEY") or key
    endpoint = os.environ.get("DS_API_ENDPOINT") or endpoint
    model = os.environ.get("DS_API_MODEL") or model
    return key, endpoint, model


def run_probe():
    """Run ds_probe status (real C++ probe). Returns parsed JSON or None."""
    exe = Handler.ds_probe
    if not os.path.isfile(exe):
        return None
    try:
        proc = subprocess.run([exe, "status", "--repo", str(REPO)],
                              capture_output=True, cwd=str(REPO), timeout=90)
        return json.loads(proc.stdout.decode("utf-8"))
    except (OSError, ValueError, subprocess.TimeoutExpired):
        return None


class Handler(BaseHTTPRequestHandler):
    server_version = "dsweb/2"
    ds_run = ""
    ds_probe = ""

    def log_message(self, fmt, *args):
        sys.stderr.write("%s - %s\n" % (self.address_string(), fmt % args))

    # --- helpers -----------------------------------------------------------
    def send_json(self, code, obj):
        body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_error_json(self, code, message):
        self.send_json(code, {"error": message})

    def read_json_body(self):
        """Read+validate a JSON object body under MAX_BODY. Returns dict, or None
        after sending an error response."""
        try:
            length = int(self.headers.get("Content-Length", ""))
        except ValueError:
            self.send_error_json(400, "missing or invalid Content-Length")
            return None
        if length < 0:
            self.send_error_json(400, "invalid Content-Length")
            return None
        if length > MAX_BODY:
            self.send_error_json(413, "request body exceeds 256 KB cap")
            return None
        raw = self.rfile.read(length)
        if len(raw) != length:
            self.send_error_json(400, "incomplete request body")
            return None
        try:
            req = json.loads(raw.decode("utf-8"))
        except (ValueError, UnicodeDecodeError):
            self.send_error_json(400, "request body is not valid JSON")
            return None
        if not isinstance(req, dict):
            self.send_error_json(400, "request body must be a JSON object")
            return None
        return req

    # --- GET ----------------------------------------------------------------
    def do_GET(self):
        parts = urlsplit(self.path)
        path = parts.path
        query = dict(p.split("=", 1) for p in parts.query.split("&") if "=" in p)
        if path == "/api/health":
            key, endpoint, model = read_ai_config()
            self.send_json(200, {
                "ok": True,
                "dsRunAvailable": os.path.isfile(self.ds_run),
                "dsProbeAvailable": os.path.isfile(self.ds_probe),
                "version": 2,
                "hasKey": bool(key),
                "ai": {"endpoint": endpoint, "model": model},
                "availability": PROBE_CACHE["data"]["availability"] if PROBE_CACHE["data"] else None,
            })
            return
        if path == "/api/probe":
            data = run_probe()
            if data is None:
                self.send_error_json(500, "ds_probe not available -- build it first")
                return
            PROBE_CACHE["data"], PROBE_CACHE["at"] = data, time.time()
            self.send_json(200, data)
            return
        if path == "/api/config":
            data = run_probe()
            if data is None:
                self.send_error_json(500, "ds_probe not available -- build it first")
                return
            PROBE_CACHE["data"], PROBE_CACHE["at"] = data, time.time()
            self.send_json(200, data)   # masked: hasKey only, never the key
            return
        if path == "/api/kb/list":
            self.kb_list()
            return
        if path == "/api/kb/read":
            self.kb_read(query)
            return
        if path == "/api/kb/image":
            self.kb_image(query)
            return
        if path == "/api/examples":
            self.examples_list()
            return
        if path == "/api/example":
            self.example_read(query)
            return
        self.serve_static(path)

    def serve_static(self, path):
        rel = unquote(path).lstrip("/")
        if not rel:
            rel = "index.html"
        target = (WEB_ROOT / rel).resolve()
        try:
            inside = os.path.commonpath([str(WEB_ROOT.resolve()), str(target)]) == str(WEB_ROOT.resolve())
        except ValueError:
            inside = False
        if not inside or not target.is_file():
            self.send_error_json(404, "not found")
            return
        ctype = MIME.get(target.suffix.lower(), "application/octet-stream")
        data = target.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    # --- knowledgebook read -------------------------------------------------
    def kb_list(self):
        files, images, dirs, total = [], [], [], 0
        for sub in KB_SUBROOTS:
            base = KB_ROOT / sub
            if not base.is_dir():
                continue
            for p in sorted(base.rglob("*")):
                rel = p.relative_to(KB_ROOT).as_posix()
                if p.is_dir():
                    dirs.append(rel)
                    continue
                if not p.is_file():
                    continue
                if p.suffix.lower() == ".md":
                    try:
                        text = p.read_text(encoding="utf-8")
                    except (OSError, UnicodeDecodeError):
                        continue
                    total += len(text.encode("utf-8"))
                    if total > MAX_KB_LIST:
                        self.send_error_json(413, "knowledgebook exceeds the list size cap")
                        return
                    files.append({"relPath": rel, "text": text})
                elif p.suffix.lower() in IMAGE_EXTS:
                    images.append(rel)
        self.send_json(200, {"files": files, "images": images, "dirs": dirs})

    def kb_read(self, query):
        target = safe_kb_rel(unquote(query.get("rel", "")))
        if target is None or not target.is_file():
            self.send_error_json(404, "not found")
            return
        try:
            text = target.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            self.send_error_json(500, "cannot read file")
            return
        self.send_json(200, {"relPath": target.relative_to(KB_ROOT).as_posix(), "text": text})

    def kb_image(self, query):
        target = safe_kb_rel(unquote(query.get("rel", "")))
        if target is None or not target.is_file() or target.suffix.lower() not in IMAGE_EXTS:
            self.send_error_json(404, "not found")
            return
        try:
            data = target.read_bytes()
        except OSError:
            self.send_error_json(500, "cannot read image")
            return
        self.send_response(200)
        self.send_header("Content-Type", MIME.get(target.suffix.lower(), "application/octet-stream"))
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def examples_list(self):
        files = []
        for sub, lang in (("cpp", "cpp"), ("interpreter", "cpp"), ("python", "python")):
            base = EXAMPLES_ROOT / sub
            if not base.is_dir():
                continue
            for p in sorted(base.glob("*")):
                if p.is_file() and p.suffix.lower() in (".cpp", ".py"):
                    files.append({"relPath": p.relative_to(EXAMPLES_ROOT).as_posix(), "language": lang})
        self.send_json(200, {"files": files})

    def example_read(self, query):
        target = safe_example_rel(unquote(query.get("rel", "")))
        if target is None or not target.is_file():
            self.send_error_json(404, "not found")
            return
        try:
            text = target.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            self.send_error_json(500, "cannot read file")
            return
        self.send_json(200, {"relPath": target.relative_to(EXAMPLES_ROOT).as_posix(), "text": text})

    # --- POST ---------------------------------------------------------------
    def do_POST(self):
        path = urlsplit(self.path).path
        if path == "/api/run":
            self.handle_run()
        elif path == "/api/config":
            self.handle_config_save()
        elif path == "/api/ai":
            self.handle_ai()
        elif path == "/api/ai/cancel":
            self.handle_ai_cancel()
        elif path == "/api/kb/save":
            self.kb_write(create=False)
        elif path == "/api/kb/create-item":
            self.kb_write(create=True)
        elif path == "/api/kb/create-category":
            self.kb_create_category()
        elif path == "/api/kb/rename":
            self.kb_rename_move(is_move=False)
        elif path == "/api/kb/move":
            self.kb_rename_move(is_move=True)
        elif path == "/api/kb/delete":
            self.kb_delete()
        elif path == "/api/kb/insert-image":
            self.kb_insert_image()
        elif path == "/api/kb/clean-images":
            self.kb_clean_images()
        else:
            self.send_error_json(404, "not found")

    def handle_run(self):
        req = self.read_json_body()
        if req is None:
            return
        source = req.get("source")
        language = req.get("language")
        backend = req.get("backend", "auto")
        steps = req.get("steps", 2000)
        timeout = req.get("timeout", 10000)
        if not isinstance(source, str) or not source.strip():
            self.send_error_json(400, "source must be a non-empty string")
            return
        if language not in LANGUAGES:
            self.send_error_json(400, "language must be cpp or python")
            return
        if backend not in BACKENDS:
            self.send_error_json(400, "backend must be auto/gdb/python/interpreter")
            return
        if not isinstance(steps, int) or isinstance(steps, bool):
            self.send_error_json(400, "steps must be an integer")
            return
        if not isinstance(timeout, int) or isinstance(timeout, bool):
            self.send_error_json(400, "timeout must be an integer")
            return
        steps = max(1, min(steps, 20000))
        timeout = max(100, min(timeout, 120000))
        if not os.path.isfile(self.ds_run):
            self.send_error_json(500, "ds_run not found -- build it first (cmake --build build/gui)")
            return
        if not RUN_LOCK.acquire(timeout=10):
            self.send_error_json(503, "server busy: another run is in progress")
            return
        tmp_dir = None
        try:
            tmp_dir = tempfile.TemporaryDirectory(prefix="dsweb-")
            src_name = "main.cpp" if language == "cpp" else "main.py"
            src_path = Path(tmp_dir.name) / src_name
            src_path.write_text(source, encoding="utf-8")
            argv = [self.ds_run, str(src_path), "--lang", language, "--backend", backend,
                    "--steps", str(steps), "--timeout", str(timeout)]
            try:
                proc = subprocess.run(argv, capture_output=True, cwd=str(REPO),
                                      timeout=timeout / 1000.0 + 30)
            except subprocess.TimeoutExpired:
                self.send_error_json(504, "ds_run exceeded the wall-clock limit")
                return
            try:
                trace = json.loads(proc.stdout.decode("utf-8"))
            except (ValueError, UnicodeDecodeError):
                self.send_error_json(500, "ds_run produced no parseable trace")
                return
            stderr = proc.stderr.decode("utf-8", "replace").strip()
            self.send_json(200, {"exitCode": proc.returncode, "trace": trace, "stderr": stderr[:2000]})
        except OSError as e:
            self.send_error_json(500, "run failed: %s" % e)
        finally:
            if tmp_dir is not None:
                tmp_dir.cleanup()
            RUN_LOCK.release()

    def handle_config_save(self):
        req = self.read_json_body()
        if req is None:
            return
        allowed = ("gxx", "gdb", "python", "apiKey", "apiEndpoint", "apiModel")
        payload = {}
        for k in allowed:
            if k in req:
                if not isinstance(req[k], str):
                    self.send_error_json(400, "%s must be a string" % k)
                    return
                payload[k] = req[k]
        if not os.path.isfile(self.ds_probe):
            self.send_error_json(500, "ds_probe not available -- build it first")
            return
        with CONFIG_LOCK:
            tmp = tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8")
            try:
                json.dump(payload, tmp, ensure_ascii=False)
                tmp.close()
                proc = subprocess.run([self.ds_probe, "save", "--config", tmp.name, "--repo", str(REPO)],
                                      capture_output=True, cwd=str(REPO), timeout=90)
                data = json.loads(proc.stdout.decode("utf-8"))
            except (OSError, ValueError, subprocess.TimeoutExpired):
                self.send_error_json(500, "cannot save config")
                return
            finally:
                try:
                    os.unlink(tmp.name)
                except OSError:
                    pass
        PROBE_CACHE["data"], PROBE_CACHE["at"] = data, time.time()
        self.send_json(200, data)   # masked

    # --- AI proxy (server holds the key; real cancel via socket close) --------
    def handle_ai(self):
        req = self.read_json_body()
        if req is None:
            return
        job_id = req.get("jobId")
        messages = req.get("messages")
        if not isinstance(job_id, str) or not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", job_id):
            self.send_error_json(400, "jobId must be 1-64 url-safe characters")
            return
        if not isinstance(messages, list) or not messages:
            self.send_error_json(400, "messages must be a non-empty array")
            return
        for m in messages:
            if not isinstance(m, dict) or not isinstance(m.get("role"), str) or not isinstance(m.get("content"), str):
                self.send_error_json(400, "each message needs string role and content")
                return
        key, endpoint, default_model = read_ai_config()
        if not key:
            self.send_error_json(503, "未配置 API 密钥，请使用离线模式（或在设置中配置密钥）")
            return
        model = req.get("model") or default_model
        if not isinstance(model, str):
            self.send_error_json(400, "model must be a string")
            return
        url = urlsplit(endpoint)
        if url.scheme not in ("http", "https") or not url.hostname:
            self.send_error_json(500, "configured AI endpoint is invalid")
            return
        cancel = threading.Event()
        conn_cls = http.client.HTTPSConnection if url.scheme == "https" else http.client.HTTPConnection
        conn = conn_cls(url.hostname, url.port, timeout=120)
        with AI_LOCK:
            AI_JOBS[job_id] = {"conn": conn, "cancel": cancel}
        try:
            payload = json.dumps({"model": model, "messages": messages, "stream": False}).encode("utf-8")
            path = url.path or "/"
            if url.query:
                path += "?" + url.query
            conn.request("POST", path, body=payload, headers={
                "Content-Type": "application/json",
                "Authorization": "Bearer " + key,
            })
            resp = conn.getresponse()
            raw = resp.read()
            if cancel.is_set():
                self.send_json(200, {"cancelled": True})
                return
            if resp.status != 200:
                self.send_error_json(502, "AI 服务返回错误（状态 %d）" % resp.status)
                return
            try:
                data = json.loads(raw.decode("utf-8"))
                content = data["choices"][0]["message"]["content"]
            except (ValueError, KeyError, IndexError, TypeError):
                self.send_error_json(502, "AI 服务响应无法解析")
                return
            self.send_json(200, {"content": content, "model": data.get("model", model)})
        except (OSError, http.client.HTTPException):
            if cancel.is_set():
                self.send_json(200, {"cancelled": True})
            else:
                self.send_error_json(504, "AI 请求超时或网络错误")
        finally:
            try:
                conn.close()
            except OSError:
                pass
            with AI_LOCK:
                AI_JOBS.pop(job_id, None)

    def handle_ai_cancel(self):
        req = self.read_json_body()
        if req is None:
            return
        job_id = req.get("jobId")
        with AI_LOCK:
            job = AI_JOBS.get(job_id) if isinstance(job_id, str) else None
        if job is None:
            self.send_json(200, {"cancelled": False})
            return
        job["cancel"].set()
        try:
            job["conn"].close()   # interrupts the blocking read in handle_ai
        except OSError:
            pass
        self.send_json(200, {"cancelled": True})

    # --- knowledgebook writes (all serialized + contained) --------------------
    def kb_write(self, create):
        req = self.read_json_body()
        if req is None:
            return
        target = safe_kb_rel(req.get("relPath"))
        text = req.get("text")
        if target is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        if not isinstance(text, str):
            self.send_error_json(400, "text must be a string")
            return
        if len(text.encode("utf-8")) > MAX_KB_FILE:
            self.send_error_json(413, "file exceeds the 1 MB cap")
            return
        if target.suffix.lower() != ".md":
            self.send_error_json(400, "only .md files can be saved")
            return
        with KB_LOCK:
            if create and target.exists():
                self.send_error_json(409, "item already exists")
                return
            if not create and not target.exists():
                self.send_error_json(404, "item not found")
                return
            try:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(text, encoding="utf-8")
            except OSError:
                self.send_error_json(500, "cannot write file")
                return
        self.send_json(200, {"relPath": target.relative_to(KB_ROOT).as_posix()})

    def kb_create_category(self):
        req = self.read_json_body()
        if req is None:
            return
        target = safe_kb_rel(req.get("relPath"))
        if target is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        if target.suffix:
            self.send_error_json(400, "category must be a folder name")
            return
        with KB_LOCK:
            if target.exists():
                self.send_error_json(409, "category already exists")
                return
            try:
                target.mkdir(parents=True, exist_ok=False)
            except OSError:
                self.send_error_json(500, "cannot create category")
                return
        self.send_json(200, {"relPath": target.relative_to(KB_ROOT).as_posix()})

    def kb_rename_move(self, is_move):
        req = self.read_json_body()
        if req is None:
            return
        old = safe_kb_rel(req.get("oldRel"))
        new = safe_kb_rel(req.get("newRel"))
        if old is None or new is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        # rename keeps the parent; move changes it. Both must stay in the same subroot.
        if old.relative_to(KB_ROOT).parts[0] != new.relative_to(KB_ROOT).parts[0]:
            self.send_error_json(400, "cannot move between KnowledgeBase and ErrorNotebook")
            return
        if not is_move and old.parent != new.parent:
            self.send_error_json(400, "rename must keep the same parent folder")
            return
        with KB_LOCK:
            if not old.exists():
                self.send_error_json(404, "source not found")
                return
            if new.exists():
                self.send_error_json(409, "target already exists")
                return
            try:
                new.parent.mkdir(parents=True, exist_ok=True)
                old.rename(new)
                if new.is_file() and new.suffix.lower() == ".md":
                    self._move_images_and_rewrite(old, new)
                if new.relative_to(KB_ROOT).parts[0] == "ErrorNotebook":
                    self._sync_error_types(new)
            except OSError:
                self.send_error_json(500, "cannot rename/move")
                return
        self.send_json(200, {"relPath": new.relative_to(KB_ROOT).as_posix()})

    def _move_images_and_rewrite(self, old, new):
        """Mirror moveItem: move images referenced by the md into the new folder,
        dedup names with _N suffix, rewrite the markdown references."""
        old_dir, new_dir = old.parent, new.parent
        if old_dir == new_dir:
            return
        try:
            content = new.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            return
        changed = False
        for m in IMAGE_RE.finditer(content):
            full, alt, target = m.group(0), m.group(1), m.group(2)
            name = img_basename(target)
            old_img = old_dir / name
            if not old_img.is_file():
                continue
            new_name = name
            stem, dot, ext = name.rpartition(".")
            counter = 1
            while (new_dir / new_name).exists():
                new_name = "%s_%d.%s" % (stem if dot else name, counter, ext) if dot else "%s_%d" % (name, counter)
                counter += 1
            try:
                old_img.rename(new_dir / new_name)
            except OSError:
                continue
            if new_name != name:
                content = content.replace(full, "![%s](%s)" % (alt, new_name))
                changed = True
        if changed:
            try:
                new.write_text(content, encoding="utf-8")
            except OSError:
                pass

    def _sync_error_types(self, path):
        """Mirror syncErrorTypes: set 错误类型 to the category path (' / ' joined)."""
        files = [path] if path.is_file() else sorted(path.rglob("*.md"))
        rel_parts = path.relative_to(KB_ROOT).parts
        for f in files:
            if not f.is_file() or f.suffix.lower() != ".md":
                continue
            try:
                content = f.read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError):
                continue
            fields, body = front_matter(content)
            if not fields:
                continue
            # category = parent folders below the ErrorNotebook root
            fparts = f.relative_to(KB_ROOT).parts
            cats = list(fparts[1:-1])
            new_type = " / ".join(cats) if cats else "/"
            if fields.get("错误类型") == new_type:
                continue
            created = fields.get("创建时间") or date.today().isoformat()
            text = compose_front_matter(new_type, split_links(fields.get("关联知识点", "")), created, body)
            try:
                f.write_text(text, encoding="utf-8")
            except OSError:
                pass

    def kb_delete(self):
        req = self.read_json_body()
        if req is None:
            return
        target = safe_kb_rel(req.get("relPath"))
        if target is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        # never delete the subroot itself
        if target == KB_ROOT / target.relative_to(KB_ROOT).parts[0]:
            self.send_error_json(400, "cannot delete a root folder")
            return
        with KB_LOCK:
            if not target.exists():
                self.send_error_json(404, "not found")
                return
            try:
                if target.is_dir():
                    import shutil
                    shutil.rmtree(target)
                else:
                    target.unlink()
            except OSError:
                self.send_error_json(500, "cannot delete")
                return
        self.send_json(200, {"deleted": target.relative_to(KB_ROOT).as_posix()})

    def kb_insert_image(self):
        req = self.read_json_body()
        if req is None:
            return
        folder = safe_kb_rel(req.get("relPath"))
        name = req.get("name")
        data_b64 = req.get("dataBase64")
        if folder is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        if not isinstance(name, str) or "/" in name or "\\" in name or name in ("", ".", ".."):
            self.send_error_json(400, "invalid image name")
            return
        ext = Path(name).suffix.lower()
        if ext not in IMAGE_EXTS:
            self.send_error_json(400, "image must be png/jpg/jpeg/bmp/gif")
            return
        if not isinstance(data_b64, str):
            self.send_error_json(400, "dataBase64 must be a string")
            return
        try:
            data = base64.b64decode(data_b64, validate=True)
        except (binascii.Error, ValueError):
            self.send_error_json(400, "dataBase64 is not valid base64")
            return
        if len(data) > MAX_IMAGE:
            self.send_error_json(413, "image exceeds the 4 MB cap")
            return
        target = (folder / name).resolve()
        try:
            if os.path.commonpath([str(KB_ROOT.resolve()), str(target)]) != str(KB_ROOT.resolve()):
                self.send_error_json(400, "invalid image path")
                return
        except ValueError:
            self.send_error_json(400, "invalid image path")
            return
        with KB_LOCK:
            try:
                folder.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
            except OSError:
                self.send_error_json(500, "cannot write image")
                return
        self.send_json(200, {"relPath": target.relative_to(KB_ROOT).as_posix()})

    def kb_clean_images(self):
        req = self.read_json_body()
        if req is None:
            return
        target = safe_kb_rel(req.get("relPath"))
        dry_run = bool(req.get("dryRun", False))
        if target is None:
            self.send_error_json(400, "invalid knowledgebook path")
            return
        folder = target if target.is_dir() else target.parent
        referenced = set()
        for md in folder.glob("*.md"):
            try:
                content = md.read_text(encoding="utf-8")
            except (OSError, UnicodeDecodeError):
                continue
            for m in IMAGE_RE.finditer(content):
                referenced.add(img_basename(m.group(2)))
        unreferenced = []
        for img in sorted(folder.iterdir()):
            if img.is_file() and img.suffix.lower() in IMAGE_EXTS and img.name not in referenced:
                unreferenced.append(img.name)
        if dry_run:
            self.send_json(200, {"unreferenced": unreferenced})
            return
        removed = []
        with KB_LOCK:
            for name in unreferenced:
                try:
                    (folder / name).unlink()
                    removed.append(name)
                except OSError:
                    pass
        self.send_json(200, {"removed": removed})


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", type=int, default=8765)
    default_exe = "ds_run.exe" if os.name == "nt" else "ds_run"
    default_probe = "ds_probe.exe" if os.name == "nt" else "ds_probe"
    ap.add_argument("--ds-run", default=str(REPO / "build" / "gui" / default_exe))
    ap.add_argument("--ds-probe", default=str(REPO / "build" / "gui" / default_probe))
    args = ap.parse_args()

    Handler.ds_run = str(Path(args.ds_run).resolve())
    Handler.ds_probe = str(Path(args.ds_probe).resolve())
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    server.daemon_threads = True
    port = server.server_address[1]
    sys.stderr.write(f"listening on 127.0.0.1:{port}\n")
    sys.stderr.flush()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())