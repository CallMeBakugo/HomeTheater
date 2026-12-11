"""Exercise the real feed, download and GPodderSync clients against a disposable HTTPS server."""

import base64
import importlib.util
import json
import os
import ssl
import subprocess
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "podlib", Path(__file__).resolve().parents[1] / "src/podcasts.py"
)
pod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pod)


class SyncTest(unittest.TestCase):
    def test_conflicting_play_actions(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = pod.Library(Path(tmp))
            self.addCleanup(lib.db.close)
            feed = "https://example.invalid/feed"
            lib.follow(feed)
            lib.db.execute(
                """INSERT INTO episodes(id,feed,guid,url,inbox,total,pos,stamp,dirty)
                VALUES('sample',?,'stable-guid',?,1,100,42,10,1)""", (feed, feed + "/new.mp3")
            )
            finish = dict(action="PLAY", timestamp=10, position=100, total=100,
                          podcast=feed, guid="stable-guid", episode=feed + "/old.mp3")

            def state():
                return tuple(lib.db.execute("SELECT played,inbox,pos FROM episodes").fetchone())

            lib.apply_actions([finish], "")
            self.assertEqual((0, 1, 42), state())
            lib.db.execute("UPDATE episodes SET dirty=0")
            lib.apply_actions([dict(finish, timestamp=9), dict(finish, timestamp=None)], "")
            lib.apply_actions([finish], "sample")
            self.assertEqual((0, 1, 42), state())
            lib.apply_actions([finish, dict(finish, action="play", position=1)], "")
            self.assertEqual((1, 0, 0), state())

    def test_import_keeps_local_progress_and_offline_queue(self):
        import sqlite3

        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            lib=pod.Library(root/"desktop")
            self.addCleanup(lib.db.close)
            lib.run("offline",{"enabled":True})
            opml=root/"feeds.opml"
            opml.write_text('<opml><body><outline xmlUrl="https://fixture.invalid/feed"/></body></opml>')
            lib.run("opml",{"file":opml.as_uri()})
            old=root/"antenna.db"
            src = sqlite3.connect(old)
            self.addCleanup(src.close)
            with src:
                src.executescript("""
                CREATE TABLE Feeds(id,title,download_url);
                CREATE TABLE FeedItems(id,feed,item_identifier,title,pubDate,read);
                CREATE TABLE FeedMedia(feeditem,download_url,position,duration,last_played_time);
                INSERT INTO Feeds VALUES(1,'Show','https://fixture.invalid/feed');
                INSERT INTO FeedItems VALUES(1,1,'episode','One',1700000000000,0);
                INSERT INTO FeedMedia VALUES(1,'https://fixture.invalid/audio',20000,90000,1700000000000);
                """)
            args={"file":old.as_uri()}
            lib.run("antenna",args)
            item=lib.snapshot()["episodes"][0]
            self.assertEqual(20,item["pos"])
            lib.run("progress",dict(id=item["id"],pos=40,total=90,played=False))
            lib.run("antenna",args)
            self.assertEqual(40,lib.snapshot()["episodes"][0]["pos"])
            self.assertEqual(1,len(lib.snapshot()["shows"]))

    def test_two_devices(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cert = root / "test.pem"
            subprocess.run(
                [
                    "openssl",
                    "req",
                    "-x509",
                    "-newkey",
                    "rsa:2048",
                    "-nodes",
                    "-days",
                    "1",
                    "-subj",
                    "/CN=localhost",
                    "-addext",
                    "subjectAltName=DNS:localhost",
                    "-keyout",
                    str(root / "key"),
                    "-out",
                    str(cert),
                ],
                check=True,
                capture_output=True,
            )
            subscriptions = set()
            actions = []
            route = "/cloud/index.php/apps/gpoddersync/"
            fail_upload = False
            fail_feed = False

            class Handler(BaseHTTPRequestHandler):
                def log_message(self, *args):
                    pass

                def reply(self, raw, mime):
                    self.send_response(200)
                    self.send_header("Content-Type", mime)
                    self.end_headers()
                    self.wfile.write(raw)

                def api(self):
                    if (
                        self.headers.get("Authorization")
                        != "Basic " + base64.b64encode(b"alice:test").decode()
                    ):
                        self.send_error(401)
                        return
                    endpoint = self.path[len(route) :]
                    if endpoint == "subscriptions":
                        result = {"add": sorted(subscriptions), "remove": []}
                    elif endpoint == "episode_action":
                        result = {"actions": [dict(a, action=a["action"].upper()) for a in actions]}
                    else:
                        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
                        if endpoint == "subscription_change/create":
                            subscriptions.update(body["add"])
                            subscriptions.difference_update(body["remove"])
                        elif endpoint == "episode_action/create":
                            if fail_upload:
                                self.send_error(503)
                                return
                            actions.extend(body)
                        else:
                            self.send_error(404)
                            return
                        result = {"timestamp": 123}
                    self.reply(json.dumps(result).encode(), "application/json")

                def do_GET(self):
                    if self.path.startswith(route):
                        self.api()
                    elif self.path == "/feed":
                        assert not self.headers.get("Authorization")
                        if fail_feed:
                            self.send_error(503)
                            return
                        items = "".join(
                            f'<item><title>Episode {i}</title><guid isPermaLink="false">{i}</guid><description>Notes {i}</description><enclosure url="{base}/{i}.mp3" type="audio/mpeg" length="3"/></item>'
                            for i in range(5)
                        )
                        self.reply(
                            f'<rss version="2.0"><channel><title>Test Show</title>{items}</channel></rss>'.encode(),
                            "application/rss+xml",
                        )
                    elif self.path.endswith(".mp3"):
                        self.reply(b"ID3", "audio/mpeg")
                    else:
                        self.send_error(404)

                def do_POST(self):
                    self.api()

            server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
            base = f"https://localhost:{server.server_port}"
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.load_cert_chain(cert, root / "key")
            server.socket = tls.wrap_socket(server.socket, server_side=True)
            threading.Thread(target=server.serve_forever, daemon=True).start()
            self.addCleanup(server.server_close)
            self.addCleanup(server.shutdown)
            credentials = {}

            def keyring(key, value=None, clear=False):
                if value is not None:
                    credentials[key] = value
                return credentials.get(key, "")

            with patch.dict(os.environ, REQUESTS_CA_BUNDLE=str(cert)), patch.object(pod, "secret", keyring):
                desktop = pod.Library(root / "desktop")
                phone = pod.Library(root / "phone")
                self.addCleanup(desktop.db.close)
                self.addCleanup(phone.db.close)
                account = dict(base=base + "/cloud", user="alice", password="test")
                desktop.run("subscribe", {"url": base + "/feed"})
                self.assertEqual(3, sum(e["inbox"] for e in desktop.snapshot()["episodes"]))
                desktop.run("account", account)
                phone.run("account", account)
                self.assertEqual(5, len(phone.snapshot()["episodes"]))
                key = phone.snapshot()["episodes"][0]["id"]
                finished = phone.snapshot()["episodes"][1]["id"]
                phone.run("progress", dict(id=key, pos=42, total=100, played=False))
                phone.run("mark", dict(id=finished, pos=0, total=0, played=True))
                fail_upload = True
                with self.assertRaises(pod.Problem):
                    phone.run("sync", {})
                self.assertEqual(
                    2, phone.db.execute("SELECT count(*) FROM episodes WHERE dirty").fetchone()[0]
                )
                fail_upload = False
                phone.run("sync", {})
                desktop.run("auto", dict(url=base + "/feed", enabled=True))
                for _ in range(2):
                    desktop.run("refresh", {"unmetered": True})
                    episodes = {e["id"]: e for e in desktop.snapshot()["episodes"]}
                    self.assertTrue(episodes[finished]["played"])
                    self.assertFalse(episodes[finished]["inbox"])
                    self.assertFalse(episodes[finished]["downloaded"])
                    self.assertEqual(0, episodes[finished]["total"])
                    self.assertTrue(episodes[key]["inbox"])
                    self.assertFalse(episodes[key]["played"])
                    self.assertEqual(42, episodes[key]["pos"])
                    self.assertTrue(episodes[key]["downloaded"])
                desktop.run("download", {"id": key})
                self.assertTrue(desktop.file(key).exists())
                self.assertIsNotNone(desktop.snapshot()["episodes"][0]["rank"])
                desktop.run("offline", dict(enabled=True))
                desktop.run("dismiss", {"id": key})
                desktop.run("offline", dict(enabled=False))
                desktop.run("refresh", {})
                expected = [dict(e, inbox=0) if e["id"] == key else e for e in episodes.values()]
                self.assertEqual(expected, desktop.snapshot()["episodes"])
                self.assertTrue(phone.snapshot()["episodes"][0]["inbox"])
                desktop.run("mark", dict(id=key, pos=0, total=100, played=True))
                self.assertFalse(desktop.file(key).exists())
                desktop.run("sync", {})
                fail_feed = True
                with self.assertRaisesRegex(pod.Problem, "1 feed"):
                    phone.run("refresh", {})
                fail_feed = False
                from_desktop = phone.snapshot()["episodes"][0]
                self.assertTrue(from_desktop["played"])
                self.assertFalse(from_desktop["inbox"])
                desktop.run("state", dict(url=base + "/feed", state="archived"))
                desktop.run("sync", {})
                phone.run("sync", {})
                self.assertEqual("unsubscribed", phone.snapshot()["shows"][0]["state"])
                desktop.run("offline", dict(enabled=True))
                with self.assertRaises(pod.Problem):
                    desktop.run("refresh", {})


if __name__ == "__main__":
    unittest.main()
