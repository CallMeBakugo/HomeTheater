"""Local podcast library and Nextcloud GPodderSync worker. One JSON request on stdin."""

import calendar
import hashlib
import json
import os
import sqlite3
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timezone
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import urljoin, urlsplit


class Problem(Exception):
    pass


def https(url):
    u = urlsplit(url)
    if u.scheme != "https" or not u.hostname or u.username is not None or u.password is not None:
        raise Problem("Enter an HTTPS URL without embedded credentials.")
    return url


def digest(value):
    return hashlib.sha256(value.encode()).hexdigest()


def seconds(value):
    try:
        result = 0
        for part in str(value).split(":"):
            result = result * 60 + int(float(part))
        return max(0, result)
    except (TypeError, ValueError):
        return 0


def parse_stamp(text):
    date = datetime.fromisoformat(text.replace("Z", "+00:00"))
    return int((date if date.tzinfo else date.replace(tzinfo=timezone.utc)).timestamp())


class Notes(HTMLParser):
    def __init__(self):
        super().__init__()
        self.parts = []
        self.link = ""

    def handle_data(self, data):
        self.parts.append(data)

    def handle_starttag(self, tag, attrs):
        if tag == "a":
            href = dict(attrs).get("href") or ""
            self.link = href if href.startswith(("https://", "http://")) else ""
        if tag in ("p", "br", "div", "li"):
            self.parts.append("\n")

    def handle_endtag(self, tag):
        if tag == "a" and self.link:
            self.parts.append(" (" + self.link + ")")
            self.link = ""


def get(url, auth=None, body=None, redirects=True):
    import requests

    session = requests.Session()
    session.trust_env = False
    session.verify = os.environ.get("REQUESTS_CA_BUNDLE") or True
    first = urlsplit(https(url)).netloc
    for _ in range(8):
        response = session.request(
            "GET" if body is None else "POST",
            https(url),
            auth=auth if urlsplit(url).netloc == first else None,
            json=body,
            allow_redirects=False,
            stream=True,
            timeout=(12, 40),
            headers={"User-Agent": "HomeTheater Podcasts"},
        )
        if 200 <= response.status_code < 300:
            return response
        response.close()
        if redirects and response.is_redirect:
            url = urljoin(url, response.headers["Location"])
        else:
            raise Problem(f"Server returned HTTP {response.status_code}.")
    raise Problem("Too many redirects.")


def read(response, limit):
    data = bytearray()
    with response:
        for chunk in response.iter_content(65536):
            data.extend(chunk)
            if len(data) > limit:
                raise Problem("Response exceeds the size limit.")
    return bytes(data)


def secret(key, value=None, clear=False):
    verb = (
        ["clear"] if clear else ["lookup"] if value is None else ["store", "--label=HomeTheater podcasts"]
    )
    p = subprocess.run(
        ["secret-tool", *verb, "application", "HomeTheater", "podcast-account", key],
        input=value,
        capture_output=True,
        text=True,
        timeout=45,
    )
    if p.returncode and not clear:
        raise Problem("Unlock the desktop keyring and check the saved password.")
    return p.stdout.rstrip("\n")


class Library:
    def __init__(self, root):
        self.root = root
        root.mkdir(mode=0o700, parents=True, exist_ok=True)
        self.db = sqlite3.connect(root / "library.sqlite", timeout=15)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.executescript("""
        CREATE TABLE IF NOT EXISTS feeds(url TEXT PRIMARY KEY, title TEXT NOT NULL, state TEXT DEFAULT 'active',
            checked INTEGER DEFAULT 0,error TEXT DEFAULT '', username TEXT DEFAULT '', auto INTEGER DEFAULT 0);
        CREATE TABLE IF NOT EXISTS episodes(id TEXT PRIMARY KEY,feed TEXT,guid TEXT,url TEXT,title TEXT,
            date INTEGER,notes TEXT,website TEXT,total INTEGER,pos INTEGER DEFAULT 0,played INTEGER DEFAULT 0,
            inbox INTEGER DEFAULT 0,stamp INTEGER DEFAULT 0,dirty INTEGER DEFAULT 0);
        CREATE INDEX IF NOT EXISTS enclosure ON episodes(feed,url);
        CREATE TABLE IF NOT EXISTS queue(id TEXT PRIMARY KEY,rank INTEGER);
        CREATE TABLE IF NOT EXISTS baseline(url TEXT PRIMARY KEY);
        CREATE TABLE IF NOT EXISTS settings(k TEXT PRIMARY KEY,v TEXT);
        """)

    def setting(self, k):
        row = self.db.execute("SELECT v FROM settings WHERE k=?", (k,)).fetchone()
        return row[0] if row else ""

    def setting_write(self, k, v):
        self.db.execute("INSERT OR REPLACE INTO settings VALUES(?,?)", (k, v))

    def file(self, key):
        return self.root / (digest(key) + ".audio")

    def snapshot(self):
        episodes = []
        for row in self.db.execute("""SELECT e.id,e.feed,e.url,e.title,e.date,e.website,e.total,e.pos,e.played,e.inbox,
                                   f.title AS show,f.username,q.rank FROM episodes e JOIN feeds f
                                   ON f.url=e.feed LEFT JOIN queue q ON q.id=e.id ORDER BY date DESC,e.rowid"""):
            r = dict(row)
            r["downloaded"] = self.file(r["id"]).is_file()
            episodes.append(r)
        return dict(
            episodes=episodes,
            shows=[dict(r) for r in self.db.execute("SELECT * FROM feeds ORDER BY title COLLATE NOCASE")],
            offline=self.setting("offline") == "1",
            base=self.setting("base"),
            user=self.setting("user"),
            last=self.setting("last"),
        )

    def follow(self, url):
        self.db.execute(
            """INSERT INTO feeds(url,title) VALUES(?,?) ON CONFLICT(url) DO UPDATE SET state='active'""",
            (https(url), urlsplit(url).hostname),
        )

    def refresh(self, url):
        import feedparser

        feed = self.db.execute("SELECT * FROM feeds WHERE url=?", (url,)).fetchone()
        auth = (feed["username"], secret(digest(url))) if feed["username"] else None
        response = get(url, auth)
        final = response.url
        doc = feedparser.parse(read(response, 16 << 20), response_headers={"content-location": final})
        if not doc.version or (doc.bozo and not doc.entries):
            raise Problem("This address did not return a readable RSS or Atom feed.")
        rows = []
        for index, entry in enumerate(doc.entries):
            link = next(
                (
                    x
                    for x in entry.enclosures
                    if not x.get("type")
                    or x.type.startswith(("audio/", "video/"))
                    or x.type == "application/octet-stream"
                ),
                None,
            )
            if not link:
                continue
            enclosure = urljoin(final, link.get("href", ""))
            try:
                https(enclosure)
            except Problem:
                continue
            guid = entry.get("id", "")
            key = digest(url + "\0" + (guid or enclosure))
            stamp = entry.get("published_parsed") or entry.get("updated_parsed")
            notes = Notes()
            content = entry.get("content") or [{}]
            notes.feed(content[0].get("value") or entry.get("summary", ""))
            rows.append(
                (
                    key,
                    url,
                    guid,
                    enclosure,
                    entry.get("title") or "Untitled episode",
                    calendar.timegm(stamp) if stamp else -index,
                    "".join(notes.parts).strip(),
                    entry.get("link", ""),
                    seconds(entry.get("itunes_duration")),
                )
            )
        rows.sort(key=lambda x: x[5], reverse=True)
        with self.db:
            for i, row in enumerate(rows):
                self.db.execute(
                    """INSERT INTO episodes(id,feed,guid,url,title,date,notes,website,total,inbox)
                    VALUES(?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET url=excluded.url,title=excluded.title,
                    date=excluded.date,notes=excluded.notes,website=excluded.website,total=MAX(total,excluded.total)""",
                    (*row, int(bool(feed["checked"]) or i < 3)),
                )
            self.db.execute(
                "UPDATE feeds SET checked=?,title=?,error='' WHERE url=?",
                (int(time.time()), doc.feed.get("title") or feed["title"], url),
            )

    def check(self, url):
        try:
            self.refresh(url)
            return True
        except Exception as e:
            with self.db:
                self.db.execute("UPDATE feeds SET error=? WHERE url=?", (message(e), url))
            return False

    def enqueue(self, key, front=False):
        if front:
            self.db.execute("DELETE FROM queue WHERE id=?", (key,))
        rank = self.db.execute(
            "SELECT coalesce(min(rank),0)-1,coalesce(max(rank),0)+1 FROM queue"
        ).fetchone()
        self.db.execute("INSERT OR IGNORE INTO queue VALUES(?,?)", (key, rank[0 if front else 1]))

    def download(self, key):
        r = self.db.execute(
            "SELECT e.url,e.feed,f.username FROM episodes e JOIN feeds f ON f.url=e.feed WHERE e.id=?",
            (key,),
        ).fetchone()
        if not r:
            raise Problem("Episode unavailable.")
        if not self.file(key).exists():
            auth = None
            if r["username"] and urlsplit(r["url"]).netloc == urlsplit(r["feed"]).netloc:
                auth = (r["username"], secret(digest(r["feed"])))
            with tempfile.NamedTemporaryFile(dir=self.root, prefix=".partial-", delete=False) as f:
                try:
                    with get(r["url"], auth) as response:
                        for chunk in response.iter_content(131072):
                            f.write(chunk)
                    if not f.tell():
                        raise Problem("The enclosure was empty.")
                    f.flush()
                    os.replace(f.name, self.file(key))
                finally:
                    Path(f.name).unlink(missing_ok=True)
        with self.db:
            self.enqueue(key)

    def auto_download(self):
        for (url,) in self.db.execute("SELECT url FROM feeds WHERE state='active' AND auto=1 AND error=''"):
            ids = self.db.execute("SELECT id FROM episodes WHERE feed=?", (url,))
            slots = 3 - sum(self.file(key).exists() for (key,) in ids)
            candidates = self.db.execute(
                "SELECT id FROM episodes WHERE feed=? AND inbox=1 AND played=0 ORDER BY date DESC", (url,)
            )
            for (key,) in candidates:
                if slots <= 0:
                    break
                if not self.file(key).exists():
                    self.download(key)
                    slots -= 1

    def progress(self, key, pos, total, played):
        row = self.db.execute("SELECT pos,played,stamp FROM episodes WHERE id=?", (key,)).fetchone()
        pos = 0 if played else max(0, int(pos))
        if not row or (row["pos"] == pos and row["played"] == played):
            return
        self.db.execute(
            """UPDATE episodes SET pos=?,total=MAX(total,?),played=?,stamp=?,dirty=1,
                        inbox=CASE WHEN ? THEN 0 ELSE inbox END WHERE id=?""",
            (pos, total, played, max(int(time.time()), row["stamp"] + 1), played, key),
        )
        if played:
            self.db.execute("DELETE FROM queue WHERE id=?", (key,))
            self.file(key).unlink(missing_ok=True)

    def apply_actions(self, actions, active):
        if not isinstance(actions, list):
            raise Problem("Unexpected GPodderSync episode history response.")
        with self.db:
            for a in actions:
                if not isinstance(a, dict) or str(a.get("action", "")).lower() != "play":
                    continue
                try:
                    ts = str(a["timestamp"])
                    stamp = int(ts) if ts.isdigit() else parse_stamp(ts)
                    pos, total = int(a["position"]), int(a.get("total") or 0)
                except (KeyError, TypeError, ValueError, OverflowError):
                    continue
                if stamp <= 0 or pos < 0:
                    continue
                row = self.db.execute(
                    """SELECT id FROM episodes WHERE feed=? AND
                    ((guid<>'' AND guid=?) OR url=?) ORDER BY (guid<>'' AND guid=?) DESC LIMIT 1""",
                    (a.get("podcast"), a.get("guid"), a.get("episode"), a.get("guid")),
                ).fetchone()
                if not row or row["id"] == active:
                    continue
                played = total > 0 and pos >= total
                # GPodderSync timestamps have second precision. A finish can follow a partial
                # checkpoint in the same second. Keep a pending local edit on a tie.
                self.db.execute(
                    """UPDATE episodes SET pos=:pos,total=max(total,:total),played=:played,stamp=:stamp,dirty=0,
                    inbox=CASE WHEN :played THEN 0 ELSE inbox END WHERE id=:id AND
                    (stamp<:stamp OR (stamp=:stamp AND dirty=0 AND played=0 AND :played))""",
                    dict(id=row["id"], pos=0 if played else pos, total=0 if played and total == 1 else total,
                         played=played, stamp=stamp),
                )

    def sync(self, active):
        base, user = self.setting("base"), self.setting("user")
        if not base:
            raise Problem("Connect a Nextcloud account first.")
        auth = (user, secret(digest(base + "\0" + user)))

        def api(route, body=None):
            raw = read(get(base + "/index.php/apps/gpoddersync/" + route, auth, body, False), 32 << 20)
            return json.loads(raw)

        subs = api("subscriptions")
        if not all(isinstance(subs.get(k), list) for k in ("add", "remove")):
            raise Problem("Unexpected GPodderSync subscription response.")
        remote = {u for u in subs["add"] if isinstance(u, str) and u.startswith("https://")} - set(
            subs["remove"]
        )
        previous = {r[0] for r in self.db.execute("SELECT url FROM baseline")}
        states = dict(self.db.execute("SELECT url,state FROM feeds"))
        local = {u for u, v in states.items() if v == "active"}
        wanted = (
            (remote | (local - previous))
            - (previous - local)
            - {u for u, v in states.items() if v == "archived"}
        )
        with self.db:
            for u in wanted - local:
                self.follow(u)
            for u in local - wanted:
                self.db.execute("UPDATE feeds SET state='unsubscribed' WHERE url=?", (u,))
        if remote != wanted:
            api(
                "subscription_change/create",
                {"add": sorted(wanted - remote), "remove": sorted(remote - wanted)},
            )["timestamp"]
        with self.db:
            self.db.execute("DELETE FROM baseline")
            self.db.executemany("INSERT INTO baseline VALUES(?)", [(u,) for u in wanted])
        for u in wanted:
            if not self.db.execute("SELECT checked FROM feeds WHERE url=?", (u,)).fetchone()[0]:
                self.check(u)
        self.apply_actions(api("episode_action")["actions"], active)
        while True:
            rows = list(self.db.execute("SELECT * FROM episodes WHERE dirty ORDER BY id LIMIT 100"))
            if not rows:
                break
            batch = []
            for r in rows:
                total = max(1, r["total"]) if r["played"] else r["total"] or -1
                a = dict(
                    action="play",
                    podcast=r["feed"],
                    episode=r["url"],
                    started=0,
                    total=total,
                    position=total if r["played"] else r["pos"],
                    timestamp=datetime.fromtimestamp(r["stamp"], timezone.utc)
                    .isoformat()
                    .replace("+00:00", "Z"),
                )
                if r["guid"]:
                    a["guid"] = r["guid"]
                batch.append(a)
            api("episode_action/create", batch)["timestamp"]
            with self.db:
                self.db.executemany(
                    "UPDATE episodes SET dirty=0 WHERE id=? AND stamp=?",
                    [(r["id"], r["stamp"]) for r in rows],
                )
        self.setting_write("last", str(int(time.time())))
        self.db.commit()

    def import_history(self, file_url):
        from urllib.parse import unquote

        path = urlsplit(file_url)
        if path.scheme != "file" or path.netloc:
            raise Problem("Choose a local AntennaPod database.")
        source = sqlite3.connect(Path(unquote(path.path)).as_uri() + "?mode=ro&immutable=1", uri=True)
        try:
            source.execute("PRAGMA trusted_schema=OFF")
            feeds = {}
            counts = {}
            with self.db:
                for feed_id, title, url in source.execute("SELECT id,title,download_url FROM Feeds"):
                    if not url or not url.startswith("https://"):
                        continue
                    self.db.execute(
                        "INSERT OR IGNORE INTO feeds(url,title) VALUES(?,?)",
                        (https(url), title or urlsplit(url).hostname),
                    )
                    feeds[feed_id] = url
                for (
                    feed_id,
                    guid,
                    title,
                    published,
                    played,
                    url,
                    position,
                    total,
                    last,
                ) in source.execute("""
                        SELECT i.feed,i.item_identifier,i.title,i.pubDate,i.read,m.download_url,m.position,
                               m.duration,m.last_played_time FROM FeedItems i JOIN FeedMedia m
                               ON m.feeditem=i.id ORDER BY i.pubDate DESC"""):
                    if feed_id not in feeds or not url or not url.startswith("https://"):
                        continue
                    feed = feeds[feed_id]
                    guid = guid or ""
                    key = digest(feed + "\0" + (guid or url))
                    count = counts.get(feed, 0)
                    counts[feed] = count + 1
                    played = int((played or 0) > 0)
                    pos = 0 if played else (position or 0) // 1000
                    stamp = max(1, (last or 0) // 1000) if played or pos else 0
                    self.db.execute(
                        """INSERT INTO episodes(id,feed,guid,url,title,date,notes,website,
                        total,pos,played,inbox,stamp,dirty) VALUES(?,?,?,?,?,?,'','',?,?,?,?,?,?)
                        ON CONFLICT(id) DO UPDATE SET total=max(total,excluded.total),
                        pos=excluded.pos,played=excluded.played,stamp=excluded.stamp,dirty=1,
                        inbox=CASE WHEN excluded.played THEN 0 ELSE inbox END WHERE excluded.stamp>stamp""",
                        (
                            key,
                            feed,
                            guid,
                            https(url),
                            title or "Untitled episode",
                            (published or 0) // 1000,
                            (total or 0) // 1000,
                            pos,
                            played,
                            int(not played and count < 3),
                            stamp,
                            int(bool(stamp)),
                        ),
                    )
        finally:
            source.close()

    def run(self, cmd, arg):
        key = arg.get("id", "")
        if self.setting("offline") == "1" and cmd in {
            "subscribe",
            "refresh",
            "account",
            "sync",
            "download",
        }:
            raise Problem("Turn off podcast offline mode to use the network.")
        if cmd == "offline":
            self.setting_write("offline", "1" if arg["enabled"] else "0")
        elif cmd == "antenna":
            self.import_history(arg["file"])
        elif cmd == "subscribe":
            url = https(arg["url"].strip())
            if arg.get("username"):
                secret(digest(url), arg["password"])
            with self.db:
                self.follow(url)
                self.db.execute("UPDATE feeds SET username=? WHERE url=?", (arg.get("username", ""), url))
            if not self.check(url):
                raise Problem("Feed saved. Check the feed address or credentials in Shows.")
        elif cmd == "opml":
            from urllib.parse import unquote
            from xml.etree import ElementTree

            path = urlsplit(arg["file"])
            if path.scheme != "file" or path.netloc:
                raise Problem("Choose a local OPML file.")
            with open(unquote(path.path), "rb") as stream:
                data = stream.read((8 << 20) + 1)
            if len(data) > 8 << 20 or b"<!DOCTYPE" in data.upper():
                raise Problem("Unsupported OPML file.")
            urls = {
                node.get("xmlUrl")
                for node in ElementTree.fromstring(data).iter("outline")
                if node.get("xmlUrl", "").startswith("https://")
            }
            if not urls:
                raise Problem("No HTTPS subscriptions found.")
            with self.db:
                for url in urls:
                    self.follow(url)
            if self.setting("offline") != "1":
                for url in urls:
                    self.check(url)
        elif cmd == "refresh":
            errors = []
            feeds = list(self.db.execute("SELECT url FROM feeds WHERE state='active'"))
            failed = sum(not self.check(url) for (url,) in feeds)
            if failed:
                errors.append(f"{failed} feed(s) could not refresh. See Shows for details.")
            if self.setting("base"):
                try:
                    self.sync(arg.get("active", ""))
                except Exception as error:
                    self.db.rollback()
                    errors.append("NextPod sync failed. " + message(error))
            if arg.get("unmetered"):
                self.auto_download()
            if errors:
                raise Problem(" ".join(errors))
        elif cmd == "account":
            base = https(arg["base"].strip()).rstrip("/")
            if (
                urlsplit(base).query
                or urlsplit(base).fragment
                or not arg["user"].strip()
                or not arg["password"]
            ):
                raise Problem("Enter the Nextcloud base URL, username and app password.")
            user = arg["user"].strip()
            # Validate the account before changing a previously working setup.
            probe = json.loads(
                read(
                    get(
                        base + "/index.php/apps/gpoddersync/subscriptions",
                        (user, arg["password"]),
                        redirects=False,
                    ),
                    32 << 20,
                )
            )
            if not isinstance(probe.get("add"), list):
                raise Problem("GPodderSync is unavailable at this address.")
            secret(digest(base + "\0" + user), arg["password"])
            with self.db:
                if (self.setting("base"), self.setting("user")) != (base, user):
                    self.db.execute("DELETE FROM baseline")
                    self.db.execute("UPDATE episodes SET dirty=1 WHERE stamp>0")
                self.setting_write("base", base)
                self.setting_write("user", user)
            self.sync(arg.get("active", ""))
        elif cmd == "disconnect":
            base, user = self.setting("base"), self.setting("user")
            secret(digest(base + "\0" + user), clear=True)
            self.db.execute("DELETE FROM settings WHERE k IN ('base','user','last')")
            self.db.execute("DELETE FROM baseline")
        elif cmd == "sync":
            self.sync(arg.get("active", ""))
        elif cmd == "state":
            if arg["state"] not in ("active", "archived", "unsubscribed"):
                raise Problem("Unknown show state.")
            self.db.execute("UPDATE feeds SET state=? WHERE url=?", (arg["state"], arg["url"]))
        elif cmd == "auto":
            self.db.execute("UPDATE feeds SET auto=? WHERE url=?", (bool(arg["enabled"]), arg["url"]))
        elif cmd == "clear":
            self.db.execute("UPDATE episodes SET inbox=0")
        elif cmd == "dismiss":
            self.db.execute("UPDATE episodes SET inbox=0 WHERE id=?", (key,))
        elif cmd in ("progress", "mark"):
            self.progress(key, int(arg["pos"]), int(arg["total"]), bool(arg["played"]))
        elif cmd == "download":
            self.download(key)
        elif cmd == "delete":
            self.file(key).unlink(missing_ok=True)
        elif cmd == "queue":
            active = arg.get("active", "")
            if arg.get("front") and active and active != key:
                ids = [
                    r[0] for r in self.db.execute("SELECT id FROM queue WHERE id<>? ORDER BY rank", (key,))
                ]
                ids.insert(ids.index(active) + 1 if active in ids else 0, key)
                self.db.executemany("INSERT OR REPLACE INTO queue(rank,id) VALUES(?,?)", enumerate(ids))
            else:
                self.enqueue(key, arg.get("front", False))
        elif cmd == "unqueue":
            self.db.execute("DELETE FROM queue WHERE id=?", (key,))
        elif cmd == "move":
            ids = [r[0] for r in self.db.execute("SELECT id FROM queue ORDER BY rank")]
            if key in ids:
                i = ids.index(key)
                ids.insert(max(0, min(len(ids) - 1, i + int(arg["step"]))), ids.pop(i))
                self.db.executemany("UPDATE queue SET rank=? WHERE id=?", enumerate(ids))
        elif cmd not in ("list", "notes"):
            raise Problem("Unknown podcast command.")
        self.db.commit()


def message(e):
    return (
        str(e)
        if isinstance(e, Problem)
        else "Podcast operation failed. Check the connection, address, and disk space."
    )


if __name__ == "__main__":
    os.umask(0o077)
    req = json.load(sys.stdin)
    lib = Library(Path(req["root"]))
    import fcntl
    try:
        with (lib.root / "operations.lock").open("a") as lock:
            if req["cmd"] not in {"list", "progress", "notes"}:
                fcntl.flock(lock, fcntl.LOCK_EX)
            lib.run(req["cmd"], req.get("args", {}))
        status = {}
    except Exception as e:
        lib.db.rollback()
        status = {"error": message(e)}
    if req["cmd"] == "notes":
        row = lib.db.execute("SELECT notes FROM episodes WHERE id=?", (req["args"]["id"],)).fetchone()
        status = {"id": req["args"]["id"], "notes": row[0] if row else ""}
    elif req["cmd"] != "progress":
        status.update(lib.snapshot())
    print(json.dumps(status))
