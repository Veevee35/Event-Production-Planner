"""Exercise the private Windows host without binding its regular phone port."""
import base64
import contextlib
import http.client
import json
import os
from pathlib import Path
import socket
import ssl
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

import server
import crew_join
from test_channels import masked

if os.name == "nt":
    try:
        import crew_host
    except ModuleNotFoundError as exc:
        if exc.name not in {"cryptography", "segno"}:
            raise
        crew_host = None
else:
    crew_host = None


@unittest.skipUnless(crew_host, "Requires Windows DPAPI, segno and cryptography from the Crew build.")
class CrewHostTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.path = self.folder / "test.sqlite3"
        self.start()

    def start(self, lan=True):
        self.admin = crew_host.operator(self.path)
        self.cert = crew_host.tls_context(self.folder, "192.168.0.70")[1] if lan else ""
        phone = "https://192.168.0.70:8793" if lan else "http://127.0.0.1:8793"
        self.desk = crew_host.CrewDesk(self.path, phone, self.cert)
        self.action("open", name="Conference")

    def action(self, op, **fields):
        return self.desk.run(self.admin, dict({"op": op, "show": "ABC"}, **fields), "127.0.0.1")

    def pair(self):
        return self.action("pair", name="Camera", channels=["Production", "Video"], days=365, whisper=True)

    def test_persistent_lan_and_recall_across_connections(self):
        pair = self.pair()
        key = json.loads(pair["pairing"])["key"]
        self.assertGreater(pair["expires"], time.time() + 364 * 86400)
        self.assertTrue(base64.b64decode(pair["qr"]).startswith(b"\x89PNG"))
        first = self.admin
        self.start()
        self.assertNotEqual(first, self.admin)
        self.assertEqual(self.action("recall", id=pair["id"]), pair)
        self.assertEqual(server.request(self.path, key, {"action": "login"})["user"]["id"], pair["id"])
        self.start(lan=False)
        usb = json.loads(self.action("recall", id=pair["id"])["pairing"])
        self.assertEqual(usb, dict(crew=1, origin="http://127.0.0.1:8793", key=key))
        self.start()
        self.assertEqual(self.action("recall", id=pair["id"]), pair)
        for file in self.folder.rglob("*"):
            if file.is_file():
                self.assertNotIn(key.encode("ascii"), file.read_bytes())
                self.assertNotIn(b"PRIVATE KEY", file.read_bytes())

    def test_legacy_and_atomic_reissue(self):
        legacy = server.request(self.path, self.admin, dict(action="grant", role="technician",
                                name="Legacy", days=1, show="ABC"))
        with self.assertRaises(server.Problem):
            self.action("recall", id=legacy["id"])
        self.action("reissue", id=legacy["id"], days=1)
        pair = self.pair()
        old_key = json.loads(pair["pairing"])["key"]
        with patch.object(crew_host, "_protect", side_effect=OSError()), self.assertRaises(server.Problem):
            self.action("reissue", id=pair["id"], days=2)
        self.assertEqual(self.action("recall", id=pair["id"]), pair)
        with patch.object(server.channels, "invalidate") as invalidate:
            replaced = self.action("reissue", id=pair["id"], days=2)
            invalidate.assert_called_once_with(self.path, account=pair["id"])
        with self.assertRaises(server.Problem):
            server.request(self.path, old_key, {"action": "login"})
        self.assertLess(replaced["expires"], time.time() + 3 * 86400)
        updated = self.action("recall", id=pair["id"])
        self.assertEqual(updated, replaced)
        new_key = json.loads(updated["pairing"])["key"]
        self.assertEqual(server.request(self.path, new_key, {"action": "login"})["user"]["id"], pair["id"])
        accounts = server.request(self.path, self.admin, dict(action="intercom", show="ABC"))["accounts"]
        current = next(a for a in accounts if a["id"] == pair["id"])
        self.assertEqual(current["channels"], ["Production", "Video"])
        self.assertTrue(current["whisper"])

    def test_access_boundaries(self):
        pair = self.pair()
        key = json.loads(pair["pairing"])["key"]
        for op in ("recall", "reissue"):
            req = dict(show="ABC", id=pair["id"], op=op, days=1)
            for token, origin in ((key, "127.0.0.1"), (self.admin, "10.0.0.24")):
                with self.assertRaises(server.Problem):
                    self.desk.run(token, req, origin)
            with self.assertRaises(server.Problem):
                self.action(op, show="other", id=pair["id"], days=1)
        with self.assertRaises(server.Problem):
            self.action("reissue", id=pair["id"], days=366)
        self.assertEqual(pair, self.action("recall", id=pair["id"]))

    def test_expiry_and_revocation_survive_restart(self):
        revoked, expired = self.pair(), self.pair()
        server.request(self.path, self.admin, dict(action="revoke", id=revoked["id"]))
        with server.connection(self.path) as db:
            db.execute("UPDATE account SET expires=1 WHERE id=?", (expired["id"],))
            self.assertIsNone(db.execute("SELECT 1 FROM crew_pairing WHERE account=?", (revoked["id"],)).fetchone())
        self.start()
        for pair in (expired, revoked):
            with self.assertRaises(server.Problem):
                server.request(self.path, json.loads(pair["pairing"])["key"], {"action": "login"})
            for op in ("recall", "reissue"):
                with self.assertRaises(server.Problem):
                    self.action(op, id=pair["id"], days=1)
        with server.connection(self.path) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM crew_pairing").fetchone()[0], 0)

    @contextlib.contextmanager
    def relay(self, alternate=None):
        """A real TLS endpoint, routed only to an ephemeral loopback port."""
        with crew_host.Station(("127.0.0.1", 0), crew_host.AppOnly) as station:
            station.database = self.path
            tls, _ = crew_host.tls_context(self.folder, "192.168.0.70")
            station.socket = tls.wrap_socket(station.socket, server_side=True, do_handshake_on_connect=False)
            t = threading.Thread(target=station.serve_forever, args=(.1,), daemon=True)
            t.start()
            original = socket.create_connection
            def connect(address, *args, **kwargs):
                if address == ("192.168.0.70", 8793):
                    address = ("127.0.0.1", station.server_port)
                self.assertEqual(address[0], "127.0.0.1")
                return original(address, *args, **kwargs)
            invite = self.folder / "relay.invite"
            invite.write_text(json.dumps(dict(origin=self.desk.phone, cert=alternate or self.cert)), encoding="utf8")
            try:
                with patch.object(socket, "create_connection", connect):
                    with crew_join.join(self.folder, invite.with_suffix(".json")) as relay:
                        self.assertFalse(invite.exists())
                        self.assertEqual(relay["phone"], self.desk.phone)
                        self.assertEqual(relay["key"], "relay")
                        yield int(relay["origin"].split(":")[-1])
            finally:
                station.shutdown()
                t.join()

    def test_desktop_relay_https_and_voice(self):
        pair = self.pair()
        key = json.loads(pair["pairing"])["key"]
        app = "http://127.0.0.1:42123"
        with self.relay() as port, contextlib.closing(http.client.HTTPConnection("127.0.0.1", port, timeout=5)) as conn:
            conn.request("OPTIONS", "/api", headers={"Origin": app})
            with conn.getresponse() as preflight:
                self.assertEqual(preflight.status, 204)
                self.assertEqual(preflight.getheader("Access-Control-Allow-Origin"), app)
            for path, origin, status in (("/api", app, 200), ("/api", app, 200), ("/api", "https://example.org", 403),
                                         ("/api", "http://127.0.0.1:123@other", 403), ("/other", app, 404)):
                conn.request("POST", path, b'{"action":"login"}', {
                    "Origin": origin, "Authorization": "Bearer " + key, "Content-Type": "application/json"
                })
                with conn.getresponse() as answer:
                    self.assertEqual(answer.status, status)
                    if status == 200:
                        self.assertEqual(json.loads(answer.read())["user"]["id"], pair["id"])

            with socket.create_connection(("127.0.0.1", port), timeout=5) as sock, sock.makefile("rb") as file:
                sock.sendall((
                    f'GET /channels HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nOrigin: {app}\r\n'
                    'Connection: keep-alive, Upgrade\r\nUpgrade: websocket\r\nSec-WebSocket-Version: 13\r\n'
                    'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n').encode())
                self.assertIn(b" 101 ", file.readline())
                while file.readline().strip():
                    pass
                sock.sendall(masked(1, json.dumps(dict(type="join", key=key, show="ABC", direct=True)).encode()))
                op, length = file.read(2)
                self.assertEqual(op, 129)
                if length in (126, 127):
                    length = int.from_bytes(file.read(2 if length == 126 else 8), "big")
                self.assertEqual(json.loads(file.read(length))["type"], "ready")

    def test_desktop_relay_requires_private_origin_and_exact_pin(self):
        for bad in ("https://127.0.0.1:8793", "http://10.0.0.1:8793", "https://example.org:8793",
                    "https://192.168.0.70:8793/path", "https://8.8.8.8:8793", "https://192.168.0.70:9999"):
            with self.assertRaises(ValueError):
                crew_join.Endpoint(dict(origin=bad, cert=self.cert))
        with tempfile.TemporaryDirectory() as other:
            wrong = crew_host.tls_context(Path(other), "192.168.0.70")[1]
            with self.assertRaises(ssl.SSLError), self.relay(wrong):
                self.fail("The relay accepted a changed certificate.")


if __name__ == "__main__":
    unittest.main()
