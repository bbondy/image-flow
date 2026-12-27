"""Local viewer with an opt-in, project-scoped collaboration API."""
import secrets
import ssl
from functools import lru_cache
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
    parser.add_argument("--collaborate", action="store_true", help="Enable local review and task controls")
    parser.add_argument("--access", type=Path, help="Serve an authenticated agent API instead of the local viewer")
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--cert")
    parser.add_argument("--key")
    args = parser.parse_args()
    accounts = {}
    if args.access:
        accounts = json.loads(args.access.read_text())
        if not isinstance(accounts, dict) or not accounts or args.collaborate:
            parser.error("Supply agent accounts separately from the interactive viewer")
        for token, identity in accounts.items():
            if (len(token) < 32 or not token.isascii() or not identity.get("author") or
                    identity["role"] not in {"artist", "critic", "director", "observer"}):
                parser.error("Invalid agent account or short token")
    if args.bind != "127.0.0.1" and not (args.cert and args.key and accounts):
        parser.error("Network listeners require --access, --cert and --key")
    if bool(args.cert) != bool(args.key) or (args.cert and not accounts):
        parser.error("Supply both --cert and --key with --access")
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

    def team(data):
        reply = subprocess.run([binary, "team", "--project", project, "--json", "-"],
                               input=json.dumps(data), text=True, capture_output=True, timeout=60)
        if reply.returncode:
            raise ValueError(reply.stderr.strip()[:512])
        value = json.loads(reply.stdout)
        value.pop("feedback", None)  # History file paths are local to the host.
        return value

    if args.collaborate:
        team({"action":"workspace"})

    @lru_cache(maxsize=4)
    def image(version, flags):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "preview.png"
            run("inspect", "--in", project, *flags, "--size", "8192", "--thumbnail", output)
            return output.read_bytes()

    # Read subscriptions without holding the project lock while workers sleep.
    def poll_inbox(payload, seconds):
        end = time.monotonic() + min(25, max(0, seconds))
        last = None
        while True:
            current = stamp(index) if index.exists() else "new"
            if last != current:
                reply = team(payload)
                if reply["messages"] or reply["reset"]:
                    return reply
                last = current
            if time.monotonic() >= end:
                return reply
            time.sleep(.25)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *parts):
            pass

        def send(self, mime, data, status=200):
            self.send_response(status)
            self.send_header("Content-Type", mime)
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Cross-Origin-Resource-Policy", "same-origin")
            self.send_header("X-Frame-Options", "DENY")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_POST(self):
            if self.path != "/api" or self.headers.get_content_type() != "application/json":
                return self.send_error(400)
            if accounts:
                supplied = self.headers.get("Authorization", "").encode()
                user = next((v for k,v in accounts.items()
                             if secrets.compare_digest(supplied, ("Bearer " + k).encode())), None)
                if not user:
                    return self.send_error(403)
            else:
                host = self.headers.get("Host")
                port = self.server.server_port
                if (host not in (f"localhost:{port}", f"127.0.0.1:{port}") or
                        self.headers.get("Origin") != f"http://{host}" or
                        self.headers.get("X-Image-Flow") != "viewer"):
                    return self.send_error(403)
                user = dict(author="human", role="director" if args.collaborate else "observer")
            try:
                size = int(self.headers.get("Content-Length", "0"))
                if not 0 < size <= 300000:
                    return self.send_error(413)
                body = json.loads(self.rfile.read(size))
                work = body["work"]
                kind = work["kind"]
                role = user["role"]
                allowed = {"help","board","focus","discover","proof","alternatives","inbox","trace"}
                if role != "observer":
                    allowed.update({"comment","subscribe","presence","task","claim","submit","reopen","escalate","spend"})
                if role in ("director","artist"):
                    allowed.update({"propose","revise","object","delegate"})
                if role in ("director","critic"):
                    allowed.update({"review","choose","vote","complete"})
                if role == "director":
                    allowed.update({"group","budget","jury","publish"})
                if not isinstance(work,dict) or not isinstance(kind,str) or kind not in allowed:
                    return self.send_error(403)
                payload = dict(action="workspace", work=work, author=user["author"])
                if "expect" in body:
                    payload["expect"] = body["expect"]
                if kind == "presence":
                    payload = {k: work[k] for k in ("intent","point","region","ttl") if k in work}
                    payload.update(action="presence",author=user["author"])
                if kind == "trace":
                    payload = dict(action="trace",point=work["point"])
                if kind == "inbox":
                    result = poll_inbox(payload,int(work.get("wait",0)))
                else:
                    result = team(payload)
                self.send("application/json", json.dumps(result).encode())
            except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as error:
                self.send("application/json", json.dumps({"error":str(error)}).encode(),409)

        def do_GET(self):
            if accounts:
                return self.send_error(403)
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
                state = {"name": project.name, "stamp": stamp(project), "timeline": [],
                         "collaborate": args.collaborate}
                peers = history / "presence.json"
                if peers.is_file() and not peers.is_symlink():
                    state["peers"] = {k:v for k,v in json.loads(peers.read_text()).items() if v["expires"] > time.time()}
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
                        state["head"] = i
                        state["version"] = log["version"]
                        state["dirty"] = log["revisions"][i].get("bounds")
                        while i >= 0:
                            if len(state["timeline"]) >= len(log["revisions"]):
                                raise ValueError("cycle")
                            rev = log["revisions"][i]
                            state["timeline"].append([i, rev["author"], len(rev["ops"]), None if rev.get("storage") == "unchanged" else rev.get("changed_pixels"),
                                                      rev.get("time"), rev.get("undo_author"),
                                                      rev.get("work",rev.get("studio",rev.get("memory",{}))).get("kind"),
                                                      [part["author"] for part in rev.get("parts",[])]])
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
                    if path == project:
                        if "tile" in query:
                            coords = [int(v) for v in query["tile"][0].split(",")]
                            if len(coords) != 4:
                                raise ValueError("Expected four coordinates")
                            flags.extend(["--tile","--region",",".join(map(str,coords))])
                        return self.send("image/png", image(stamp(project),tuple(flags)))
                    run("inspect", "--in", path, *flags, "--size", "8192", "--thumbnail", output)
                    return self.send("image/png", output.read_bytes())
            self.send_error(404)

    with ThreadingHTTPServer((args.bind, args.port), Handler) as server:
        if args.cert:
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.load_cert_chain(args.cert,args.key)
            server.socket = context.wrap_socket(server.socket, server_side=True)
        scheme = "https" if args.cert else "http"
        print(f"{scheme}://{args.bind}:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
