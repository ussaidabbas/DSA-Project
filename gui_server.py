#!/usr/bin/env python3
"""
Bridge between the browser GUI and the C++ planner.  Python standard library only.

    python gui_server.py              (Windows: py gui_server.py)

What it does
  1. Starts the compiled planner as a child process:  planner --serve
     (if the program is not built yet, it tries to compile it with g++ first)
  2. Serves viewer.html, campus3d.js and the vendored Three.js files on http://127.0.0.1:8000/
  3. Forwards every command the page sends (POST /cmd) to the planner, one line in, one JSON line out.

All the real work (graph, heap, AVL, sorting, routing) stays in the C++ program.
This script only moves text between the browser and the planner.
"""
import argparse
import http.server
import os
import shutil
import subprocess
import sys
import threading
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                       # folder that holds campus_evacuation_planner.cpp
SOURCE = os.path.join(ROOT, "campus_evacuation_planner.cpp")
EXE = "planner.exe" if os.name == "nt" else "planner"


def find_or_build_planner(explicit):
    """Return the path of the planner program, building it with g++ if needed."""
    if explicit:
        return explicit
    for folder in (ROOT, HERE, os.getcwd()):
        path = os.path.join(folder, EXE)
        if os.path.isfile(path) and os.path.getmtime(path) >= os.path.getmtime(SOURCE):
            return path
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        sys.exit("The planner is not built and no C++ compiler (g++) was found.\n"
                 "Build it yourself:  g++ -std=c++11 -O2 campus_evacuation_planner.cpp -o planner")
    out = os.path.join(ROOT, EXE)
    print("Building the planner with", os.path.basename(compiler), "...")
    result = subprocess.run([compiler, "-std=c++11", "-O2", SOURCE, "-o", out])
    if result.returncode != 0:
        sys.exit("Build failed - fix the compiler errors above and run this script again.")
    return out


class Planner:
    """The C++ child process. One command at a time (a lock protects the pipe)."""

    def __init__(self, path):
        self.path = path
        self.lock = threading.Lock()
        self.proc = None
        self.start()

    def start(self):
        self.proc = subprocess.Popen([self.path, "--serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     universal_newlines=True, encoding="utf-8", bufsize=1)

    def ask(self, command):
        command = " ".join(command.split())          # one clean line: no newlines can sneak extra commands in
        with self.lock:
            if self.proc.poll() is not None:         # planner crashed or was closed: start a fresh one
                self.start()
            self.proc.stdin.write(command + "\n")
            self.proc.stdin.flush()
            reply = self.proc.stdout.readline()
            if not reply:
                raise RuntimeError("planner closed unexpectedly")
            return reply

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()


class Handler(http.server.BaseHTTPRequestHandler):
    planner = None
    port = 0

    def log_message(self, fmt, *args):               # keep the terminal quiet
        pass

    def host_ok(self):
        """Only accept requests addressed to this machine (blocks other web pages from driving the planner)."""
        host = self.headers.get("Host", "")
        origin = self.headers.get("Origin")
        allowed = ("127.0.0.1:%d" % self.port, "localhost:%d" % self.port)
        return host in allowed and (origin is None or origin in ["http://" + a for a in allowed])

    def send_bytes(self, code, body, kind, cache="no-store"):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", cache)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if not self.host_ok():
            return self.send_bytes(403, b"forbidden", "text/plain")
        if self.path in ("/", "/index.html", "/viewer.html"):
            with open(os.path.join(HERE, "viewer.html"), "rb") as f:
                return self.send_bytes(200, f.read(), "text/html; charset=utf-8")
        if self.path == "/campus3d.js":                                          # the 3D scene (our own file)
            return self.send_file(os.path.join(HERE, "campus3d.js"), "no-store")
        if self.path.startswith("/vendor/"):                                     # Three.js copy: plain file names only
            name = self.path[len("/vendor/"):]
            path = os.path.join(HERE, "vendor", name)
            if name and name == os.path.basename(name) and os.path.isfile(path):
                return self.send_file(path, "public, max-age=86400")
        if self.path.startswith("/models/"):                                     # 3D model files: plain .glb names only
            name = self.path[len("/models/"):]
            path = os.path.join(HERE, "models", name)
            if name.endswith(".glb") and name == os.path.basename(name) and os.path.isfile(path):
                return self.send_file(path, "public, max-age=3600")
        self.send_bytes(404, b"not found", "text/plain")

    def send_file(self, path, cache):
        kind = "application/javascript; charset=utf-8" if path.endswith(".js") else "model/gltf-binary" if path.endswith(".glb") else "text/plain; charset=utf-8"
        try:
            with open(path, "rb") as f:
                self.send_bytes(200, f.read(), kind, cache)
        except OSError:
            self.send_bytes(404, b"not found", "text/plain")

    def do_POST(self):
        if self.path != "/cmd" or not self.host_ok():
            return self.send_bytes(403, b"forbidden", "text/plain")
        length = min(int(self.headers.get("Content-Length", "0") or 0), 300)    # commands are tiny
        command = self.rfile.read(length).decode("utf-8", "replace")
        try:
            reply = self.planner.ask(command)
            self.send_bytes(200, reply.encode("utf-8"), "application/json")
        except Exception as error:                                              # tell the page instead of hanging
            self.send_bytes(500, ('{"error":"%s"}' % str(error).replace('"', "'")).encode(), "application/json")


def main():
    parser = argparse.ArgumentParser(description="Browser GUI for the Campus Evacuation Planner")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--planner", help="path of the compiled planner program")
    parser.add_argument("--no-browser", action="store_true", help="do not open the page automatically")
    args = parser.parse_args()

    planner = Planner(find_or_build_planner(args.planner))
    Handler.planner = planner
    server = None
    for port in range(args.port, args.port + 20):                # use the next free port if 8000 is taken
        try:
            Handler.port = port
            server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
            break
        except OSError:
            continue
    if server is None:
        sys.exit("No free port found near %d." % args.port)

    url = "http://127.0.0.1:%d/" % server.server_address[1]
    print("Campus Evacuation Planner GUI running at", url, "(press Ctrl+C to stop)")
    if not args.no_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        planner.stop()
        server.server_close()


if __name__ == "__main__":
    main()
