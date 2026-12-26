"""Run a focused, event-driven reviewer or artist on a local or remote project."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import time
import urllib.error
import urllib.request
from urllib.parse import urlsplit

from tools.ensemble import team, parallel


class Client:
    def __init__(self, project=None, author=None, url=None):
        self.project, self.author, self.url = project, author, url
        if url:
            endpoint = urlsplit(url)
            if endpoint.scheme != "https" and not (
                endpoint.scheme == "http" and endpoint.hostname in ("127.0.0.1", "localhost")
            ):
                raise ValueError("Use TLS for a remote API")
            self.token = os.environ["IFLOW_TOKEN"]

    def call(self, kind, expect=None, **fields):
        data = dict(work=dict(kind=kind, **fields))
        if expect is not None:
            data["expect"] = expect
        if self.project:
            return team(self.project, author=self.author, action="workspace", **data)
        req = urllib.request.Request(
            self.url,
            data=json.dumps(data).encode(),
            headers={"Content-Type": "application/json", "Authorization": "Bearer " + self.token},
        )
        try:
            with urllib.request.urlopen(req, timeout=95) as response:
                return json.load(response)
        except urllib.error.HTTPError as error:
            with error:
                if error.code == 409:
                    raise RuntimeError(json.load(error)["error"]) from error
                raise

    def wait(self, after):
        """Watch the atomic index, never hold the project lock across a wait."""
        last = None
        while True:
            if self.project:
                index = Path(str(self.project) + ".history") / "index.json"
                stamp = index.stat().st_ino, index.stat().st_mtime_ns
                if stamp == last:
                    time.sleep(0.25)
                    continue
                last = stamp
            result = self.call("inbox", after=after, wait=25)
            if result["reset"] or result["messages"]:
                return result


def triage(client, path=None):
    """File at most one outstanding task per measured issue, across all workers."""
    board = client.call("board")
    result = client.call("discover", expect=board["version"], **({"path": path} if path else {}))
    tasks = list(board["workspace"]["tasks"].values())
    version = result["version"]
    created = []
    for issue in result["suggestions"]:
        if any(
            t["state"] != "done" and t.get("path") == issue["path"] and t["title"] == issue["title"]
            for t in tasks
        ):
            continue
        issue = dict(issue, id="finding-" + str(version + 1), watch=[issue["path"]])
        result = client.call(expect=version, **issue)
        version = result["version"]
        created.append(issue)
        tasks.append(dict(issue, state="open"))
    return {"created": created, "version": version, "head": result["head"]}


def run_policy(policy, view):
    env = os.environ.copy()
    env.pop("IFLOW_TOKEN", None)
    run = subprocess.run(
        [policy.resolve(strict=True)],
        input=json.dumps(view),
        env=env,
        stdout=subprocess.PIPE,
        text=True,
        timeout=120,
        check=True,
    )
    return json.loads(run.stdout)


def explore(client, view, choices, policy):
    """Finish all private searches before submitting any of the competing drafts."""
    if not client.project or not isinstance(choices, list) or not 2 <= len(choices) <= 12:
        raise ValueError("Supply 2..12 directions for a local project")
    for choice in choices:
        for key in ("id", "author", "direction"):
            if not isinstance(choice.get(key), str) or not choice[key].strip():
                raise ValueError("Give each alternative an id, author and direction")
    ids = [c["id"] for c in choices]
    if len(set(ids)) != len(ids):
        raise ValueError("Duplicate proposal id")
    board = client.call("board", expect=view["version"])["workspace"]
    if any(i in board["proposals"] for i in ids):
        raise ValueError("Proposal id already in use")

    def attempt(choice):
        response = run_policy(policy, dict(view, alternative=choice))
        if (
            not isinstance(response, dict)
            or response.get("kind") != "propose"
            or not response.get("ops")
            or not response.get("why")
        ):
            raise ValueError("Each alternative must propose operations with a reason")
        return {k: response[k] for k in ("ops", "why", "watch") if k in response}

    drafts = parallel(choices, attempt, len(choices))
    version = view["version"]
    for choice, draft in zip(choices, drafts):
        artist = Client(client.project, choice["author"])
        result = artist.call("propose", expect=version, id=choice["id"], **draft)
        version = result["version"]
    return client.call("alternatives", expect=version, ids=ids)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--project", type=Path)
    source.add_argument("--url", help="Full /api URL, with IFLOW_TOKEN in the environment")
    parser.add_argument("--author")
    parser.add_argument("--path")
    parser.add_argument("--region", nargs=4, type=int)
    parser.add_argument("--thumbnail", action="store_true")
    parser.add_argument("--thread", action="append", default=[])
    parser.add_argument(
        "--policy", type=Path, help="Trusted JSON executable. Omit to print observations."
    )
    parser.add_argument(
        "--explore", type=Path, help="Local JSON list of alternative directions for parallel policy calls"
    )
    parser.add_argument("--watch", action="store_true")
    parser.add_argument("--triage", action="store_true")
    args = parser.parse_args()
    if args.explore and (not args.project or not args.policy or args.watch or args.triage):
        parser.error("--explore needs --project and --policy in one-shot mode")
    if args.project and not args.author:
        parser.error("Supply --author for local work")
    if not args.triage and not args.path and not args.region:
        parser.error("Choose --path or --region")
    if args.watch and not (args.path or args.thread):
        parser.error("Subscribe to a path or thread")
    client = Client(args.project.resolve(strict=True) if args.project else None, args.author, args.url)
    if args.watch:
        board = client.call("board")
        client.call(
            "subscribe",
            expect=board["version"],
            paths=[args.path] if args.path else [],
            threads=args.thread,
        )
    messages = []
    while True:
        try:
            if args.triage:
                view = triage(client, args.path)
                cursor = view["head"]
            else:
                scope = dict(thumbnail=args.thumbnail)
                if args.path:
                    scope["path"] = args.path
                if args.region:
                    scope["region"] = args.region
                view = client.call("focus", **scope)
                cursor = view["head"]
                view["messages"] = messages
                if args.explore:
                    view = explore(client, view, json.loads(args.explore.read_text()), args.policy)
                elif args.policy:
                    action = run_policy(args.policy, view)
                    if action is None:
                        view = dict(waiting=True, head=cursor)
                    else:
                        if action["kind"] not in {
                            "propose",
                            "revise",
                            "review",
                            "comment",
                            "task",
                            "claim",
                            "submit",
                            "escalate",
                        }:
                            raise ValueError("Unsupported worker action")
                        view = client.call(expect=view["version"], **action)
                        cursor = view["head"]
            print(json.dumps(view), flush=True)
        except RuntimeError as error:
            if not args.watch or "Stale version" not in str(error):
                raise
            time.sleep(0.2)
            continue
        if not args.watch:
            break
        messages = client.wait(cursor)["messages"]


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
