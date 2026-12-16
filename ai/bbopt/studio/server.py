import json
import mimetypes
import os
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from . import api

STATIC = Path(__file__).resolve().parent / "static"
# Types for the few kinds of file the page is made of
TYPES = {".html": "text/html", ".css": "text/css", ".js": "text/javascript", ".svg": "image/svg+xml", ".woff2": "font/woff2"}


# Answers the page files and the API, one request at a time per thread
class StudioHandler(BaseHTTPRequestHandler):
    def do_GET(self) -> None:
        if self.path.startswith("/api/"):
            self.send_json(*api.handle("GET", self.path, ""))
        else:
            self.send_static()

    def do_POST(self) -> None:
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length).decode("utf-8", errors="replace")
        self.send_json(*api.handle("POST", self.path, body))

    # Send one answer as JSON
    def send_json(self, status: int, data: object) -> None:
        payload = json.dumps(data).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.write_body(payload)

    # Send one file of the page, never anything outside the static folder
    def send_static(self) -> None:
        name = self.path.split("?", 1)[0].lstrip("/") or "index.html"
        path = (STATIC / name).resolve()
        if STATIC not in path.parents or not path.is_file():
            self.send_json(404, {"error": f"no file {name}"})
            return
        payload = path.read_bytes()
        kind = TYPES.get(path.suffix) or mimetypes.guess_type(path.name)[0] or "application/octet-stream"
        self.send_response(200)
        self.send_header("Content-Type", f"{kind}; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.write_body(payload)

    # The page may close a connection while we answer, that is not an error
    def write_body(self, payload: bytes) -> None:
        try:
            self.wfile.write(payload)
        except ConnectionError:
            pass

    # Keep the console quiet apart from errors
    def log_message(self, format: str, *args) -> None:
        pass


# A server on the given host and port, port 0 picks a free one
def make_server(host: str = "127.0.0.1", port: int = 8765) -> ThreadingHTTPServer:
    server = ThreadingHTTPServer((host, port), StudioHandler)
    server.daemon_threads = True
    return server


# Start the server and open the page in the browser
def serve(port: int = 8765, open_browser: bool = True) -> None:
    # Builds use every core here, the result is the same as one core
    os.environ.setdefault("BBOPT_PARALLEL", "1")
    server = make_server("127.0.0.1", port)
    url = f"http://127.0.0.1:{server.server_address[1]}/"
    print(f"Breadboard Studio is running at {url}, press Ctrl+C to stop")
    if open_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
