"""Serve the face mockup with caching off, so a reload always shows the latest parts and page.

usage (repo venv):  venv\\Scripts\\python.exe tools\\face_mockup\\serve.py [port]   (default 8765), then open http://localhost:8765
"""
import functools
import http.server
import pathlib
import sys


class NoCache(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
handler = functools.partial(NoCache, directory=str(pathlib.Path(__file__).parent))
http.server.ThreadingHTTPServer(("127.0.0.1", port), handler).serve_forever()
