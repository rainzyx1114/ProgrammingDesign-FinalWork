#!/usr/bin/env python3
"""Snapshot the knowledgebook into web/js/kb_bundle.js for the offline file:// viewer.

The bundle is read-only data: the same {relPath, text} files the server's
/api/kb/list returns (text newline-normalized like QIODevice::Text), plus any
markdown-referenced images embedded as base64 data URIs. It lets file:// browse,
search and ground offline AI retrieval without a server. Source markdown is never
modified. Regenerate after editing the knowledgebook.

usage: python scripts/make_web_kb.py
"""
import base64
import json
import posixpath
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
KB_ROOT = REPO / "knowledgebook"
SUBROOTS = ("KnowledgeBase", "ErrorNotebook")
IMAGE_EXTS = {".png", ".jpg", ".jpeg", ".bmp", ".gif"}
IMAGE_MIME = {".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg",
              ".bmp": "image/bmp", ".gif": "image/gif"}
IMAGE_RE = re.compile(r"!\[([^\]]*)\]\(([^)]+)\)")
# Mirrors serve.py / notebook_index.cpp: only the two subroots are exposed.
MAX_BUNDLE = 8 * 1024 * 1024


def img_basename(target):
    return re.split(r"[\\/]", target)[-1]


def main() -> int:
    files, images, dirs = [], {}, []
    total = 0
    for sub in SUBROOTS:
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
                text = p.read_text(encoding="utf-8")  # universal newlines -> \n
                total += len(text.encode("utf-8"))
                files.append({"relPath": rel, "text": text})
                folder = posixpath.dirname(rel)
                for m in IMAGE_RE.finditer(text):
                    name = img_basename(m.group(2))
                    full = posixpath.join(folder, name) if folder else name
                    img = KB_ROOT / full
                    if full in images or not img.is_file() or img.suffix.lower() not in IMAGE_EXTS:
                        continue
                    data = img.read_bytes()
                    total += len(data)
                    mime = IMAGE_MIME[img.suffix.lower()]
                    images[full] = "data:%s;base64,%s" % (mime, base64.b64encode(data).decode("ascii"))
    if total > MAX_BUNDLE:
        print("knowledgebook exceeds the 8 MB bundle cap; not writing", file=sys.stderr)
        return 1

    payload = {"files": files, "images": images, "dirs": dirs}
    # "</" inside a classic script would close the <script> tag early.
    body = json.dumps(payload, ensure_ascii=False).replace("</", "<\\/")
    js = ("// Generated snapshot of knowledgebook/ for the offline file:// viewer.\n"
          "// Regenerate with scripts/make_web_kb.py; do not edit by hand.\n"
          "(function (global) {\n"
          '"use strict";\n'
          "global.DS = global.DS || {};\n"
          f"global.DS.kbBundle = {body};\n"
          '})(typeof globalThis !== "undefined" ? globalThis : this);\n')
    out = REPO / "web" / "js" / "kb_bundle.js"
    out.write_text(js, encoding="utf-8")
    print("kb_bundle.js: %d files, %d images, %d bytes" % (len(files), len(images), len(js.encode("utf-8"))))
    return 0


if __name__ == "__main__":
    sys.exit(main())