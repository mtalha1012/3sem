import json
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from . import api

STATIC = Path(__file__).resolve().parent / "static"
# Types for the few kinds of file the page is made of
TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".js": "text/javascript; charset=utf-8", ".svg": "image/svg+xml", ".png": "image/png",
         ".pdf": "application/pdf"}


# Find the file for a page path, None when there is no such file
def static_file(path):
    name = path.split("?", 1)[0].lstrip("/") or "landing.html"
    if name.startswith("results/"):
        return api.result_file(name[len("results/"):])
    file = (STATIC / name).resolve()
    if STATIC not in file.parents or not file.is_file():
        return None
    return file


# Answers the page files, the saved charts and the API
class StudioHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/api/"):
            self.send_json(*api.handle("GET", self.path))
        else:
            self.send_static()

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length).decode("utf-8", errors="replace")
        self.send_json(*api.handle("POST", self.path, body))

    # Send one answer as JSON
    def send_json(self, status, data):
        payload = json.dumps(data).encode("utf-8")
        self.send_bytes(status, "application/json; charset=utf-8", payload)

    # Send one file, never anything outside the static or results folder
    def send_static(self):
        file = static_file(self.path)
        if file is None:
            self.send_json(404, {"error": "No such file"})
            return
        kind = TYPES.get(file.suffix, "application/octet-stream")
        self.send_bytes(200, kind, file.read_bytes())

    # Send a status, a type and the bytes
    def send_bytes(self, status, kind, payload):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(payload)

    # Keep the console quiet apart from errors
    def log_message(self, format, *args):
        pass


# A server on the given host and port, port 0 picks a free one
def make_server(host="127.0.0.1", port=8766):
    server = ThreadingHTTPServer((host, port), StudioHandler)
    server.daemon_threads = True
    return server


# Start the server and open the page in the browser
def serve(port=8766, open_browser=True):
    server = make_server("127.0.0.1", port)
    url = f"http://127.0.0.1:{server.server_address[1]}/"
    print(f"VNE Studio is running at {url}, press Ctrl+C to stop", flush=True)
    if open_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
