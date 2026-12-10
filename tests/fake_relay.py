#!/usr/bin/env python3
"""Fake diagnostics relay for the upload test (never the live service). Usage: fake_relay.py PORT OUTDIR SIGNATURE [MODE]
POST / with Content-Type application/zip. MODE (default ok): ok | 500 (always answers 500) | 413 (always answers 413).
Mirrors the real Worker: 405 not POST, 403 wrong X-App-Signature, 413 over 25 MB, 400 body is not a zip (PK\\x03\\x04),
200 {"ok":true,"file":...}. A stored report is OUTDIR/<file>; OUTDIR/last_request.json holds method, path and headers."""
import json, os, sys
from http.server import BaseHTTPRequestHandler, HTTPServer

PORT, OUT, SIG = int(sys.argv[1]), sys.argv[2], sys.argv[3]
MODE = sys.argv[4] if len(sys.argv) > 4 else "ok"
COUNT = [0]

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def _send(self, code, text, ctype="text/plain"):
        b = text.encode()
        self.send_response(code); self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def _other(self):
        self._send(405, "Method Not Allowed")
    do_GET = do_PUT = do_DELETE = _other
    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        body = self.rfile.read(n)
        open(os.path.join(OUT, "last_request.json"), "w").write(json.dumps(
            {"method": "POST", "path": self.path, "size": n, "magic": body[:4].hex(),
             "headers": {k: v for k, v in self.headers.items()}}))
        if self.headers.get("X-App-Signature") != SIG: return self._send(403, "Forbidden")
        if MODE == "500": return self._send(500, "Upload failed: injected")
        if MODE == "413" or n > 25 * 1024 * 1024: return self._send(413, "Payload Too Large (Max 25MB)")
        if body[:4] != b"PK\x03\x04": return self._send(400, "Invalid file format: must be a zip archive")
        COUNT[0] += 1
        name = "diag-%s-%s-%d.zip" % (self.headers.get("X-App-ID", "unknown-app"), self.headers.get("X-App-Version", "unknown-ver"), COUNT[0])
        open(os.path.join(OUT, name), "wb").write(body)
        self._send(200, json.dumps({"ok": True, "file": name}), "application/json")

HTTPServer(("127.0.0.1", PORT), H).serve_forever()
