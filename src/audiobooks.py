"""Audiobookshelf catalog, managed downloads, and resumable multipart playback."""

import concurrent.futures
import contextlib
import fcntl
import hashlib
import ipaddress
import json
import math
import os
import re
import secrets
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import quote, unquote, urlsplit

import requests


class Problem(Exception):
    pass


def address(value):
    value = value.strip().rstrip("/")
    u = urlsplit(value)
    host = u.hostname or ""
    try:
        ip = ipaddress.ip_address(host)
        lan = any(ip in net for net in LAN_NETWORKS if ip.version == net.version)
    except ValueError:
        lan = host == "localhost" or host.endswith(".local") or "." not in host
    if (
        not host
        or u.username is not None
        or u.password is not None
        or u.query
        or u.fragment
        or not (u.scheme == "https" or (u.scheme == "http" and lan))
    ):
        raise Problem("Enter an HTTPS server address, or an HTTP address on your LAN.")
    return value


LAN_NETWORKS = tuple(
    ipaddress.ip_network(n)
    for n in (
        "10.0.0.0/8",
        "172.16.0.0/12",
        "192.168.0.0/16",
        "127.0.0.0/8",
        "169.254.0.0/16",
        "::1/128",
        "fc00::/7",
        "fe80::/10",
    )
)


def keyring(scope, tokens=None, clear=False):
    verb = (
        ["clear"]
        if clear
        else ["lookup"]
        if tokens is None
        else ["store", "--label=HomeTheater Audiobookshelf"]
    )
    p = subprocess.run(
        ["secret-tool", *verb, "application", "HomeTheater", "audiobookshelf", scope],
        input=json.dumps(tokens) if tokens is not None else None,
        capture_output=True,
        text=True,
        timeout=30,
    )
    if p.returncode:
        raise Problem("Unlock the desktop keyring or reconnect to Audiobookshelf.")
    return json.loads(p.stdout) if tokens is None and not clear else None


def segment(value):
    if not value or value in (".", "..") or "/" in value or "\\" in value:
        raise Problem("Invalid Audiobookshelf item identifier.")
    return quote(value, safe="")


def request(base, method, path, **kwargs):
    with requests.Session() as session:
        # Use only the selected account's credentials, including on hosts listed in .netrc.
        session.trust_env = False
        response = session.request(
            method,
            base + path,
            allow_redirects=False,
            timeout=(6, 30),
            verify=os.environ.get("REQUESTS_CA_BUNDLE") or True,
            **kwargs,
        )
    if not 200 <= response.status_code < 300:
        response.close()
        raise Problem(f"Audiobookshelf returned HTTP {response.status_code}.")
    return response


class Api:
    def __init__(self, base, scope):
        self.base = base
        self.scope = scope
        self.tokens = None
        self.lock = threading.RLock()

    def call(self, method, path, **opts):
        headers = dict(opts.pop("headers", {}))
        with self.lock:
            if self.tokens is None:
                self.tokens = keyring(self.scope)
            access = self.tokens["access"]
        headers["Authorization"] = "Bearer " + access
        try:
            return request(self.base, method, path, headers=headers, **opts)
        except Problem as error:
            if "HTTP 401." not in str(error):
                raise
        with self.lock:
            if self.tokens["access"] == access:
                if not self.tokens.get("refresh"):
                    raise Problem("Sign in to Audiobookshelf again.")
                user = request(
                    self.base,
                    "POST",
                    "/auth/refresh",
                    headers={"x-refresh-token": self.tokens["refresh"], "x-return-tokens": "true"},
                ).json()["user"]
                updated = credentials(user)
                keyring(self.scope, updated)
                self.tokens = updated
            headers["Authorization"] = "Bearer " + self.tokens["access"]
        return request(self.base, method, path, headers=headers, **opts)


def credentials(user):
    token = user.get("accessToken") or user.get("token")
    if not token:
        raise Problem("The server did not return a login token.")
    return {"access": token, "refresh": user.get("refreshToken") or ""}


def tracklist(media, item):
    tracks = []
    for t in media.get("tracks", []):
        path = [unquote(x) for x in urlsplit(t["contentUrl"]).path.split("/")]
        if len(path) < 4 or path[-3:-1] != [item, "file"]:
            raise Problem("Unsupported audiobook file URL.")
        meta = t.get("metadata") or {}
        ext = meta.get("ext", "").lower().lstrip(".")
        duration = float(t["duration"])
        if not math.isfinite(duration) or duration <= 0:
            raise Problem("Audiobookshelf did not report a valid track duration.")
        tracks.append(
            dict(
                path="/api/items/" + segment(item) + "/file/" + segment(path[-1]),
                duration=duration,
                ext=ext if re.fullmatch("[a-z0-9]{1,8}", ext) else "audio",
                size=int(meta.get("size", 0)),
            )
        )
    if not tracks:
        raise Problem("This title has no playable audio.")
    return tracks


class Proxy:
    """Only serve the selected book's files. Bearer credentials stay on the server connection."""

    def __init__(self):
        self.server = None
        self.routes = {}

    def clear(self):
        self.routes = {}

    def urls(self, api, tracks):
        proxy = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def serve(self, head=False):
                target = proxy.routes.get(self.path)
                if not target:
                    self.send_error(404)
                    return
                api, path = target
                try:
                    headers = {"Accept-Encoding": "identity"}
                    if self.headers.get("Range"):
                        headers["Range"] = self.headers["Range"]
                    with api.call("GET", path, headers=headers, stream=True) as resp:
                        self.send_response(resp.status_code)
                        for key in ("Content-Type", "Content-Length", "Content-Range", "Accept-Ranges"):
                            if key in resp.headers:
                                self.send_header(key, resp.headers[key])
                        self.end_headers()
                        if not head:
                            for block in resp.iter_content(131072):
                                self.wfile.write(block)
                except (BrokenPipeError, ConnectionResetError):
                    pass
                except Exception:
                    self.close_connection = True
                    if not self.wfile.closed:
                        with contextlib.suppress(OSError):
                            self.send_error(502)

            do_GET = serve

            def do_HEAD(self):
                self.serve(True)

        if self.server is None:
            self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
            threading.Thread(target=self.server.serve_forever, daemon=True).start()
        token = secrets.token_urlsafe(32)
        routes = {f"/{token}/{i}": (api, t["path"]) for i, t in enumerate(tracks)}
        self.routes = routes
        return [f"http://127.0.0.1:{self.server.server_port}" + p for p in routes]


class Library:
    def __init__(self, root):
        self.root = root
        root.mkdir(parents=True, exist_ok=True, mode=0o700)
        with self.db() as db:
            db.execute("PRAGMA journal_mode=WAL")
            db.executescript("""
            CREATE TABLE IF NOT EXISTS settings(k TEXT PRIMARY KEY,v TEXT NOT NULL);
            CREATE TABLE IF NOT EXISTS books(scope TEXT,id TEXT,title TEXT,author TEXT,shelf TEXT,duration REAL,
                visible INT DEFAULT 1,position REAL DEFAULT 0,finished INT DEFAULT 0,stamp INTEGER DEFAULT 0,
                dirty INT DEFAULT 0,copy TEXT DEFAULT '',PRIMARY KEY(scope,id));
            """)
        self.api = None
        self.proxy = Proxy()

    @contextlib.contextmanager
    def db(self):
        conn = sqlite3.connect(self.root / "books.sqlite", timeout=15)
        conn.row_factory = sqlite3.Row
        try:
            with conn:
                yield conn
        finally:
            conn.close()

    def settings(self):
        with self.db() as db:
            return dict(db.execute("SELECT k,v FROM settings"))

    def set(self, **kwargs):
        with self.db() as db:
            db.executemany("INSERT OR REPLACE INTO settings VALUES(?,?)", kwargs.items())

    def client(self):
        s = self.settings()
        if not s.get("scope"):
            raise Problem("Connect to Audiobookshelf first.")
        if not self.api or self.api.scope != s["scope"]:
            self.api = Api(s["base"], s["scope"])
        return self.api

    def snapshot(self):
        s = self.settings()
        with self.db() as db:
            rows = [
                dict(r)
                for r in db.execute(
                    "SELECT id,title,author,shelf,duration,position,finished,dirty,copy FROM books WHERE scope=? AND (visible OR copy!='') ORDER BY title COLLATE NOCASE",
                    (s.get("scope", ""),),
                )
            ]
        for r in rows:
            manifest = r.pop("copy")
            r["saved"] = bool(manifest)
            r["local"] = bool(
                manifest and json.loads(manifest)["complete"] and self.local_files(json.loads(manifest))
            )
        return dict(**s, rows=rows)

    def login(self, base, username, password):
        base = address(base)
        user = request(
            base,
            "POST",
            "/login",
            json={"username": username, "password": password},
            headers={"x-return-tokens": "true"},
        ).json()["user"]
        scope = hashlib.sha256((base + "\0" + user["id"]).encode()).hexdigest()
        tokens = credentials(user)
        keyring(scope, tokens)
        self.set(base=base, scope=scope, user=user.get("username", username))
        self.api = Api(base, scope)
        self.api.tokens = tokens
        self.proxy.clear()
        self.refresh()

    def catalog(self):
        api = self.client()
        shelves = api.call("GET", "/api/libraries").json()["libraries"]
        rows = []
        for shelf in shelves:
            if shelf.get("mediaType") != "book":
                continue
            count = 0
            for page in range(100000):
                data = api.call(
                    "GET",
                    f"/api/libraries/{segment(shelf['id'])}/items",
                    params=dict(minified=1, limit=100, page=page),
                ).json()
                for r in data["results"]:
                    m = r["media"]
                    meta = m["metadata"]
                    if not m.get("numTracks", m.get("numAudioFiles", 0)):
                        continue
                    rows.append(
                        (
                            api.scope,
                            r["id"],
                            meta.get("title") or "Untitled",
                            meta.get("authorName") or "",
                            shelf["name"],
                            m.get("duration") or 0,
                        )
                    )
                count += len(data["results"])
                if count >= data["total"] or not data["results"]:
                    break
        with self.db() as db:
            db.execute("UPDATE books SET visible=0 WHERE scope=?", (api.scope,))
            db.executemany(
                """INSERT INTO books(scope,id,title,author,shelf,duration) VALUES(?,?,?,?,?,?)
                ON CONFLICT(scope,id) DO UPDATE SET title=excluded.title,author=excluded.author,shelf=excluded.shelf,
                duration=excluded.duration,visible=1""",
                rows,
            )

    def progress(self, scope, key, position, duration, finished):
        if not math.isfinite(position) or not math.isfinite(duration):
            return
        with self.db() as db:
            db.execute(
                """UPDATE books SET position=?,finished=?,dirty=1,stamp=max(stamp+1,?) WHERE scope=? AND id=?
                       AND (abs(position-?)>0.1 OR finished!=?)""",
                (max(0, position), finished, int(time.time() * 1000), scope, key, position, finished),
            )

    def sync(self):
        api = self.client()
        remote = {
            p["libraryItemId"]: p
            for p in api.call("GET", "/api/me").json()["mediaProgress"]
            if not p.get("episodeId")
        }
        with self.db() as db:
            for row in db.execute(
                "SELECT id FROM books WHERE scope=? AND dirty=0 AND stamp>0", (api.scope,)
            ).fetchall():
                if row["id"] not in remote:
                    db.execute(
                        "UPDATE books SET position=0,finished=0,stamp=0 WHERE scope=? AND id=? AND dirty=0",
                        (api.scope, row["id"]),
                    )
            for key, p in remote.items():
                db.execute(
                    """UPDATE books SET position=?,finished=?,stamp=?,dirty=0 WHERE scope=? AND id=? AND stamp<?""",
                    (
                        p.get("currentTime") or 0,
                        bool(p.get("isFinished")),
                        p["lastUpdate"],
                        api.scope,
                        key,
                        p["lastUpdate"],
                    ),
                )
            pending = list(
                db.execute("SELECT * FROM books WHERE scope=? AND dirty=1 AND visible=1", (api.scope,))
            )
        for r in pending:
            path = "/api/me/progress/" + segment(r["id"])
            if remote.get(r["id"], {}).get("isFinished") and not r["finished"] and r["position"] > 0:
                api.call("PATCH", path, json={"isFinished": False})
            api.call(
                "PATCH",
                path,
                json=dict(
                    currentTime=r["position"],
                    duration=r["duration"],
                    progress=1 if r["finished"] else min(1, r["position"] / max(1, r["duration"])),
                    isFinished=bool(r["finished"]),
                ),
            )
            with self.db() as db:
                # Preserve checkpoints written during the upload, including one made just before its acknowledgement.
                db.execute(
                    """UPDATE books SET dirty=(stamp!=?),stamp=CASE WHEN stamp!=? THEN max(stamp,?) ELSE stamp END
                           WHERE scope=? AND id=?""",
                    (r["stamp"], r["stamp"], int(time.time() * 1000) + 1, api.scope, r["id"]),
                )

    def refresh(self):
        self.catalog()
        self.sync()

    def book(self, key):
        scope = self.settings().get("scope", "")
        with self.db() as db:
            row = db.execute("SELECT * FROM books WHERE scope=? AND id=?", (scope, key)).fetchone()
        if not row:
            raise Problem("This audiobook is unavailable.")
        return dict(row)

    def tracks(self, key):
        media = (
            self.client().call("GET", "/api/items/" + segment(key), params={"expanded": 1}).json()["media"]
        )
        return tracklist(media, key)

    @staticmethod
    def local_files(manifest):
        folder = Path(manifest["dir"])
        try:
            stat = folder.lstat()
            if folder.is_symlink() or [stat.st_dev, stat.st_ino] != manifest["identity"]:
                return []
            paths = []
            for part in manifest["parts"]:
                path = folder / part["name"]
                stat = path.lstat()
                if (
                    path.is_symlink()
                    or [stat.st_dev, stat.st_ino] != part["identity"]
                    or stat.st_size != part["bytes"]
                ):
                    return []
                paths.append(str(path))
            return paths
        except OSError:
            return []

    def save_copy(self, row, manifest):
        with self.db() as db:
            db.execute(
                "UPDATE books SET copy=? WHERE scope=? AND id=?",
                (json.dumps(manifest) if manifest else "", row["scope"], row["id"]),
            )

    def remove(self, row):
        if not row["copy"]:
            return
        m = json.loads(row["copy"])
        folder = Path(m["dir"])
        if folder.exists() and not folder.is_symlink():
            with contextlib.ExitStack() as stack:
                fd = os.open(folder, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
                stack.callback(os.close, fd)
                st = os.fstat(fd)
                if [st.st_dev, st.st_ino] == m["identity"]:
                    for part in m["parts"]:
                        try:
                            st = os.stat(part["name"], dir_fd=fd, follow_symlinks=False)
                        except FileNotFoundError:
                            continue
                        if [st.st_dev, st.st_ino] == part["identity"]:
                            os.unlink(part["name"], dir_fd=fd)
                    with contextlib.suppress(OSError):
                        folder.rmdir()
        self.save_copy(row, None)

    def download(self, key, notify):
        row = self.book(key)
        if row["copy"]:
            raise Problem("Remove the existing local copy before downloading again.")
        folder = Path(self.settings().get("folder", ""))
        if not folder.is_absolute() or not folder.is_dir():
            raise Problem("Choose a download folder first.")
        tracks = self.tracks(key)
        name = re.sub(r"[^\w .-]", "_", row["title"])[:48].strip(" .") or "Audiobook"
        dest = Path(tempfile.mkdtemp(dir=folder, prefix=name + " - "))
        st = dest.stat()
        manifest = dict(dir=str(dest), identity=[st.st_dev, st.st_ino], complete=False, parts=[])
        self.save_copy(row, manifest)
        try:
            for i, track in enumerate(tracks, 1):
                notify(f"Downloading file {i} of {len(tracks)}")
                filename = f"{i:03}.{track['ext']}"
                with (dest / filename).open("xb") as out:
                    st = os.fstat(out.fileno())
                    part = dict(
                        name=filename, identity=[st.st_dev, st.st_ino], bytes=0, duration=track["duration"]
                    )
                    manifest["parts"].append(part)
                    self.save_copy(row, manifest)
                    with self.client().call(
                        "GET",
                        track["path"] + "/download",
                        stream=True,
                        headers={"Accept-Encoding": "identity"},
                    ) as response:
                        for block in response.iter_content(262144):
                            out.write(block)
                    part["bytes"] = out.tell()
                    if not part["bytes"] or (track["size"] and part["bytes"] != track["size"]):
                        raise Problem("Incomplete audiobook download.")
            manifest["complete"] = True
            self.save_copy(row, manifest)
        except Exception:
            self.remove(self.book(key))
            raise

    def prepare(self, key, local_scope=None):
        row = self.book(key)
        if local_scope is not None and row["scope"] != local_scope:
            raise Problem("The audiobook account has changed.")
        m = json.loads(row["copy"]) if row["copy"] else {}
        paths = self.local_files(m) if m.get("complete") else []
        if paths:
            durations = [p["duration"] for p in m["parts"]]
        else:
            if local_scope is not None:
                raise Problem("The downloaded files are unavailable.")
            tracks = self.tracks(key)
            paths = self.proxy.urls(self.client(), tracks)
            durations = [p["duration"] for p in tracks]
        return dict(
            id=key,
            scope=row["scope"],
            title=row["title"],
            author=row["author"],
            pos=0 if row["finished"] else row["position"],
            parts=[dict(path=p, duration=d) for p, d in zip(paths, durations)],
        )


def worker(root):
    lib = Library(root)
    out_lock = threading.Lock()

    def emit(**data):
        with out_lock:
            print(json.dumps(data), flush=True)

    def command(cmd, args):
        result = {}
        try:
            # Coordinate stateful operations even when two app windows are open.
            with (root / "operations.lock").open("a") as lock:
                fcntl.flock(lock, fcntl.LOCK_EX)
                if cmd == "login":
                    lib.login(args["base"], args["user"], args["password"])
                elif cmd == "disconnect":
                    s = lib.settings()
                    if s.get("scope"):
                        keyring(s["scope"], clear=True)
                    lib.set(scope="", base="", user="")
                    lib.api = None
                    lib.proxy.clear()
                elif cmd == "refresh":
                    lib.refresh()
                elif cmd == "sync":
                    lib.sync()
                elif cmd == "folder":
                    u = urlsplit(args["url"])
                    path = Path(unquote(u.path))
                    if u.scheme != "file" or u.netloc or not path.is_absolute() or not path.is_dir():
                        raise Problem("Choose a local download folder.")
                    lib.set(folder=str(path.resolve()))
                    if args.get("downloadId"):
                        lib.download(args["downloadId"], lambda text: emit(notice=text))
                elif cmd == "play":
                    result["play"] = lib.prepare(args["id"])
                elif cmd == "download":
                    lib.download(args["id"], lambda text: emit(notice=text))
                elif cmd == "remove":
                    lib.remove(lib.book(args["id"]))
                elif cmd != "list":
                    raise Problem("Unknown audiobook command.")
        except Problem as error:
            result["error"] = str(error)
        except requests.RequestException:
            result["error"] = "Could not reach Audiobookshelf. Check the connection and server address."
        except OSError:
            result["error"] = "Could not access the download folder or desktop keyring."
        except Exception:
            result["error"] = "Audiobookshelf returned an unexpected response."
        emit(done=cmd, library=lib.snapshot(), **result)

    with concurrent.futures.ThreadPoolExecutor(max_workers=1) as jobs:
        for line in sys.stdin:
            req = json.loads(line)
            cmd = req["cmd"]
            args = req.get("args", {})
            if cmd == "progress":
                try:
                    lib.progress(
                        args["scope"], args["id"], args["position"], args["duration"], args["finished"]
                    )
                except sqlite3.Error:
                    emit(notice="Could not save audiobook progress.")
            elif cmd == "localPlay":
                try:
                    emit(localPlay=lib.prepare(args["id"], local_scope=args["scope"]))
                except (Problem, OSError, sqlite3.Error):
                    emit(localPlay={}, error="The downloaded audiobook is unavailable.")
            else:
                jobs.submit(command, cmd, args)
        emit(flushed=True)


if __name__ == "__main__":
    os.umask(0o077)
    worker(Path(sys.argv[1]))
