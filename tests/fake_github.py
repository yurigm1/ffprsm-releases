#!/usr/bin/env python3
"""Fake GitHub contents API for the upload test. Usage: fake_github.py PORT OUTDIR TOKEN
Accepts PUT /repos/<owner>/<repo>/contents/<path> with 'Authorization: Bearer TOKEN'."""
import base64, json, os, sys
from http.server import BaseHTTPRequestHandler, HTTPServer

PORT, OUT, TOKEN = int(sys.argv[1]), sys.argv[2], sys.argv[3]

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def _send(self, code, obj):
        b = json.dumps(obj).encode()
        self.send_response(code); self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.headers.get("Authorization") != f"Bearer {TOKEN}":
            return self._send(401, {"message": "Bad credentials"})
        parts = self.path.split("/")  # '', repos, owner, repo, branches, name
        if len(parts) == 6 and parts[1] == "repos" and parts[4] == "branches" and parts[2] + "/" + parts[3] == "me/repo" and parts[5] == "inbox":
            return self._send(200, {"name": "inbox"})
        return self._send(404, {"message": "Not Found"})
    def do_PUT(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if self.headers.get("Authorization") != f"Bearer {TOKEN}":
            return self._send(401, {"message": "Bad credentials"})
        parts = self.path.split("/")  # '', repos, owner, repo, contents, path...
        if len(parts) < 6 or parts[1] != "repos" or parts[4] != "contents":
            return self._send(404, {"message": "Not Found"})
        req = json.loads(body)
        data = base64.b64decode(req["content"])
        name = os.path.basename(self.path)
        open(os.path.join(OUT, name), "wb").write(data)
        meta = {"path": "/".join(parts[5:]), "repo": f"{parts[2]}/{parts[3]}", "branch": req.get("branch"),
                "message": req.get("message"), "committer": req.get("committer"), "author": req.get("author"),
                "headers": {k: v for k, v in self.headers.items() if k != "Authorization"}}
        open(os.path.join(OUT, "last_request.json"), "w").write(json.dumps(meta))
        self._send(201, {"content": {"path": meta["path"]}})

HTTPServer(("127.0.0.1", PORT), H).serve_forever()
