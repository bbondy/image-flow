"""Read-only localhost viewer. Only the selected project and its revisions are served."""
import argparse
import json
import subprocess
import tempfile
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit


def main():
    parser = argparse.ArgumentParser(prog="image_flow serve")
    parser.add_argument("--project", required=True, type=Path)
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--animation", type=Path)
    args = parser.parse_args()
    project = args.project.resolve(strict=True)
    animation = args.animation.resolve(strict=True) if args.animation else None
    if animation and animation.suffix.lower() != ".gif":
        parser.error("expected a .gif animation")
    history = Path(str(project) + ".history")
    index = history / "index.json"
    binary = Path(__file__).with_name("image_flow")
    html = Path(__file__).with_name("viewer.html").read_bytes()

    def run(*argv):
        result = subprocess.run([binary, *argv], capture_output=True, check=True, timeout=30)
        return json.loads(result.stdout)

    run("info", "--in", project, "--json")

    def stamp(path):
        s = path.stat()
        return f"{s.st_ino}-{s.st_mtime_ns}-{s.st_size}"

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *parts):
            pass

        def send(self, mime, data):
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Cross-Origin-Resource-Policy", "same-origin")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            port = self.server.server_port
            host = self.headers.get("Host")
            if host not in (f"localhost:{port}", f"127.0.0.1:{port}") or self.headers.get("Origin", f"http://{host}") != f"http://{host}":
                return self.send_error(403)
            try:
                self.route()
            except (BrokenPipeError, ConnectionResetError):
                pass
            except (ValueError, OSError, KeyError, IndexError, subprocess.SubprocessError):
                self.send_error(400, "Could not load preview")

        def route(self):
            url = urlsplit(self.path)
            query = parse_qs(url.query)
            if url.path == "/":
                return self.send("text/html; charset=utf-8", html)
            if url.path == "/animation" and animation:
                return self.send("image/gif", animation.read_bytes())
            if url.path == "/status":
                state = {"name": project.name, "stamp": stamp(project), "timeline": []}
                if animation:
                    state["animation"] = stamp(animation)
                if index.is_file():
                    state["stamp"] += stamp(index)
                    claims = history / "reservations.json"
                    if claims.is_file() and not claims.is_symlink():
                        active = [r for r in json.loads(claims.read_text())["claims"] if r["expires"] > time.time()]
                        state["reservations"] = active
                        state["stamp"] += f"-{stamp(claims)}-{len(active)}"
                    if query.get("known") != [state["stamp"]]:
                        log = json.loads(index.read_text())
                        i = log["head"]
                        while i >= 0:
                            if len(state["timeline"]) >= len(log["revisions"]):
                                raise ValueError("cycle")
                            rev = log["revisions"][i]
                            state["timeline"].append([i, rev["author"], len(rev["ops"]), rev.get("changed_pixels"),
                                                      rev.get("time"), rev.get("undo_author")])
                            i = rev["parent"]
                        state["timeline"].reverse()
                return self.send("application/json", json.dumps(state).encode())
            if url.path == "/feedback":
                revision = int(query["revision"][0])
                kind = query["kind"][0]
                if (kind not in ("before", "after", "diff") or revision < 1 or history.is_symlink()
                        or revision >= len(json.loads(index.read_text())["revisions"])):
                    return self.send_error(400)
                path = history / f"{revision}-{kind}.png"
                if path.is_symlink():
                    return self.send_error(403)
                return self.send("image/png", path.read_bytes())
            with tempfile.TemporaryDirectory() as folder:
                path = project
                if "revision" in query:
                    revision = int(query["revision"][0])
                    if revision < 0 or not index.is_file() or history.is_symlink():
                        return self.send_error(400)
                    path = Path(folder) / "snapshot.iflow"
                    run("history", "--project", project, "--branch", path, "--at", str(revision))
                if url.path == "/tree":
                    tree = run("info", "--in", path, "--json")
                    return self.send("application/json", json.dumps(tree).encode())
                if url.path == "/image":
                    output = Path(folder) / "preview.png"
                    flags = []
                    for option in ("hide", "show"):
                        for selector in query.get(option, []):
                            if not selector.startswith("@"):
                                raise ValueError("invalid selector")
                            flags.extend(["--" + option, selector])
                    run("inspect", "--in", path, *flags, "--size", "8192", "--thumbnail", output)
                    return self.send("image/png", output.read_bytes())
            self.send_error(404)

    with ThreadingHTTPServer(("127.0.0.1", args.port), Handler) as server:
        print(f"http://127.0.0.1:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
