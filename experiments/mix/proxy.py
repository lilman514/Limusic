"""Serve generated WAV fixtures over the desktop player's loopback transport."""
import contextlib
import http.server
import threading
import uuid


@contextlib.contextmanager
def serve(root):
    types = {".wav": "audio/wav", ".mp3": "audio/mpeg", ".webm": "audio/webm",
             ".m4a": "audio/mp4", ".flac": "audio/flac"}
    paths = {"/" + str(uuid.uuid4()): p for p in root.iterdir() if p.suffix in types}

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            path = paths.get(self.path)
            if path is None:
                self.send_error(404)
                return
            size = path.stat().st_size
            offset = 0
            if "Range" in self.headers:
                offset = int(self.headers["Range"].split("=")[1].split("-")[0])
                self.send_response(206)
                self.send_header("Content-Range", f"bytes {offset}-{size - 1}/{size}")
            else:
                self.send_response(200)
            self.send_header("Content-Type", types[path.suffix])
            self.send_header("Content-Length", str(size - offset))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            with path.open("rb") as f:
                f.seek(offset)
                try:
                    while chunk := f.read(65536):
                        self.wfile.write(chunk)
                except (ConnectionResetError, BrokenPipeError, ConnectionAbortedError):
                    pass

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            base = f"http://127.0.0.1:{server.server_port}"
            yield {p.stem: base + name for name, p in paths.items()}
        finally:
            server.shutdown()
