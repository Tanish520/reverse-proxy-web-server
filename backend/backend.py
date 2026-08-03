#!/usr/bin/env python3

import json
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def send_body(self, status, body, extra_headers=None):
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        for name, value in extra_headers or []:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)
        self.close_connection = True

    def do_GET(self):
        if self.path == "/slow":
            time.sleep(2)

        status = 500 if self.path == "/error" else 200
        headers = []
        if self.path == "/private":
            headers.append(("Cache-Control", "private"))
        elif self.path == "/no-store":
            headers.append(("Cache-Control", "no-store"))
        elif self.path == "/cookie":
            headers.append(("Set-Cookie", "session=demo"))

        body = json.dumps({"path": self.path}).encode()
        self.send_body(status, body, headers)

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        self.send_body(200, body)


if __name__ == "__main__":
    server = ThreadingHTTPServer(("127.0.0.1", 9000), Handler)
    print("Backend listening on http://127.0.0.1:9000", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
