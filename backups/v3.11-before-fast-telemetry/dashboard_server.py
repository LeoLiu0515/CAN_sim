#!/usr/bin/env python3
"""Serve tools/dashboard.html and stream the board's live state to it.

Deliberately standard library only - no Flask, no websockets package. The
board's data flows one way (board -> browser), which is exactly what
Server-Sent Events do over plain HTTP, so http.server is enough and this
adds no new pip install on top of the pygame/pyserial the controller
script already needs.

The COM port stays owned by ds4_control.py: this module never touches
serial, it only reads a snapshot callback that process passes in. That is
what lets the dashboard and the controller share one board - Windows will
not let two processes open the same COM port.
"""

import http.server
import json
import os
import threading
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
_HTML_PATH = os.path.join(_HERE, "dashboard.html")
# three.js is vendored under tools/vendor/ rather than pulled from a CDN: this
# is a local hardware tool and should not stop working on a machine with no
# internet, or when a CDN changes what a version tag points at.
_VENDOR_DIR = os.path.join(_HERE, "vendor")

# How often the SSE stream pushes a snapshot. The board itself only updates
# a few times a second; the page interpolates between whatever it gets, so
# pushing faster than this buys nothing but CPU.
_PUSH_HZ = 15


class _Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    snapshot = staticmethod(lambda: {})   # replaced in start()

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path in ("/", "/index.html", "/dashboard.html"):
            self._serve_page()
        elif path == "/events":
            self._serve_events()
        elif path.startswith("/vendor/"):
            self._serve_static(_VENDOR_DIR, path[len("/vendor/"):])
        elif path == "/car3d.js":
            self._serve_static(_HERE, "car3d.js")
        else:
            self.send_error(404)

    # An ES module is rejected outright by the browser unless its MIME type
    # is a JavaScript one, and DRACOLoader needs a real wasm type to use
    # WebAssembly.instantiateStreaming - so this table cannot fall back to
    # octet-stream for the types the page actually depends on.
    _TYPES = {
        ".js": "text/javascript; charset=utf-8",
        ".wasm": "application/wasm",
        ".glb": "model/gltf-binary",
        ".png": "image/png",
        ".jpg": "image/jpeg",
        ".hdr": "application/octet-stream",
    }

    def _serve_static(self, directory, name):
        # One optional subdirectory (draco/) is allowed; anything else with a
        # separator, and anything dotted, is refused rather than trusting the
        # browser not to ask for ../../something.
        parts = name.split("/")
        if (not name or len(parts) > 2 or "\\" in name
                or any(p in ("", ".", "..") or p.startswith(".") for p in parts)):
            self.send_error(404)
            return
        full = os.path.join(directory, *parts)
        # Belt and braces: the resolved path must still be inside the root.
        if os.path.commonpath([os.path.realpath(full),
                               os.path.realpath(directory)]) != os.path.realpath(directory):
            self.send_error(404)
            return
        if not os.path.isfile(full):
            self.send_error(404)
            return
        try:
            with open(full, "rb") as fh:
                body = fh.read()
        except OSError:
            self.send_error(404)
            return
        ext = os.path.splitext(full)[1].lower()
        self.send_response(200)
        self.send_header("Content-Type", self._TYPES.get(ext, "application/octet-stream"))
        self.send_header("Content-Length", str(len(body)))
        # No caching for our own module: editing car3d.js and refreshing
        # should show the edit. Vendored assets never change in place, and
        # the car model is 1.6 MB - not worth re-sending on every reload.
        self.send_header("Cache-Control",
                         "no-store" if directory == _HERE else "max-age=86400")
        self.end_headers()
        self.wfile.write(body)

    def _serve_page(self):
        try:
            with open(_HTML_PATH, "rb") as fh:
                body = fh.read()
        except OSError:
            self.send_error(500, "dashboard.html not found next to dashboard_server.py")
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        # Always re-read from disk: editing dashboard.html and hitting
        # refresh should show the edit, not a cached copy.
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _serve_events(self):
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "keep-alive")
        self.end_headers()
        interval = 1.0 / _PUSH_HZ
        try:
            while True:
                payload = json.dumps(self.snapshot(), separators=(",", ":"))
                self.wfile.write(("data: " + payload + "\n\n").encode("utf-8"))
                self.wfile.flush()
                time.sleep(interval)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError, OSError):
            return   # browser tab closed or reloaded; EventSource reconnects on its own

    def log_message(self, *args):
        pass   # the terminal belongs to the controller's fixed status panel


class _Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def start(snapshot_fn, port=8000, host="127.0.0.1"):
    """Start the dashboard server on a daemon thread.

    snapshot_fn must return a JSON-serialisable dict of the current board
    state; it is called once per push per connected browser, so it should
    be cheap and must be safe to call from another thread.

    Returns the bound port (which differs from the requested one if that
    was taken), or None if it could not bind at all - the controller keeps
    working without a dashboard in that case rather than refusing to run.
    """
    _Handler.snapshot = staticmethod(snapshot_fn)
    for candidate in range(port, port + 10):
        try:
            srv = _Server((host, candidate), _Handler)
        except OSError:
            continue   # port busy (often a previous run still shutting down)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        return candidate
    return None
