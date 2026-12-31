"""Exercise rehearsal return and Windows pairing lifecycle using disposable show data."""
import base64
import json
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import rehearsal69
import server
import test_crew_host
import test_server
from test_audit_collaboration import Sandbox


def grey_atlas():
    """Valid 1280x1080 monochrome JPEG, with no dependency on a camera or image library."""
    def segment(kind, payload):
        return bytes((255, kind)) + (len(payload) + 2).to_bytes(2, "big") + payload

    # Each 8x8 block has zero DC difference and a single end-of-block code.
    huffman = b"\x01" + bytes(16)
    jpeg = (b"\xff\xd8" + segment(219, bytes([0] + [1] * 64))
            + segment(192, bytes.fromhex("08 0438 0500 01 01 11 00"))
            + segment(196, b"\x00" + huffman + b"\x10" + huffman)
            + segment(218, bytes.fromhex("01 01 00 00 3f 00"))
            + bytes(160 * 135 * 2 // 8) + b"\xff\xd9")
    return base64.b64encode(jpeg).decode("ascii")


class Rehearsal(Sandbox):
    def setUp(self):
        super().setUp()
        self.listen()
        self.at = 0
        clock = patch.object(rehearsal69, "time", SimpleNamespace(monotonic=lambda: self.at))
        clock.start()
        self.addCleanup(clock.stop)
        test_server.Cases.field(self)
        self.lease = self.video("start")["lease"]
        self.frame = dict(lease=self.lease, jpeg=grey_atlas(), grid=3, program="Camera 2", preview="Wide")
        self.video("frame", **self.frame)

    def video(self, op, key=None, status=200, **fields):
        code, result = self.post(key or self.key, "rehearsal69", show="set", op=op, **fields)
        self.assertEqual(code, status, op)
        return result

    def test_fifteen_viewers_receive_only_the_latest_frame(self):
        viewers = [self.account(f"Camera {i}", "technician") for i in range(15)]
        first = self.race(viewers, lambda _, key: self.video("read", key))
        stamp = first[0]["stamp"]
        for answer in first:
            self.assertEqual(answer["stamp"], stamp)
            self.assertEqual(answer["jpeg"], self.frame["jpeg"])
            self.assertEqual(answer["program"], "Camera 2")
            self.assertEqual(answer["grid"], 3)
        self.at += .015
        self.assertTrue(self.video("frame", **dict(self.frame, program="Burst"))["skipped"])
        unchanged = self.race(viewers, lambda _, key: self.video("read", key, after=stamp))
        self.assertEqual(unchanged, [dict(live=True, stamp=stamp)] * 15)
        for name in ("Camera 3", "Camera 4"):
            self.at += .08
            self.video("frame", **dict(self.frame, program=name))
        current = self.race(viewers, lambda _, key: self.video("read", key, after=stamp))
        self.assertEqual([item["program"] for item in current], ["Camera 4"] * 15)
        self.assertNotEqual(current[0]["stamp"], stamp)
        self.assertEqual(len({item["stamp"] for item in current}), 1)

    def test_stalled_picture_blanks_and_expired_publisher_cannot_overwrite_new_one(self):
        self.at = 2.6
        self.assertEqual(self.video("read"), {"live": False})
        self.video("start", status=409)
        self.at = 6.1
        next_lease = self.video("start")["lease"]
        self.video("frame", status=409, **self.frame)
        self.video("frame", **dict(self.frame, lease=next_lease, program="New room"))
        self.assertEqual(self.video("read")["program"], "New room")
        self.video("stop", lease=next_lease)
        self.assertEqual(self.video("read"), {"live": False})

    def test_invalid_replacement_preserves_last_complete_picture(self):
        self.at += .1
        for change in (dict(grid=5), dict(jpeg=""), dict(jpeg=self.frame["jpeg"][:-8])):
            self.video("frame", status=422, **dict(self.frame, **change))
        self.assertEqual(self.video("read")["jpeg"], self.frame["jpeg"])

    def test_live_assignment_follows_suspension_and_withdrawal(self):
        crew = self.account("Audio", "technician")
        key = crew["key"]
        self.assertTrue(self.video("read", key)["live"])
        plan = self.run_as("intercom", show="set")
        for names, code in (([], 403), (["Audio"], 200)):
            plan = self.run_as("intercom", show="set", op="assign", version=plan["version"],
                               id=crew["id"], channels=names)
            self.video("read", key, status=code)
        self.run_as("withdraw", show="set", tag=self.base["tag"])
        self.video("read", key, status=403)

    def test_delete_and_restore_must_start_a_fresh_return(self):
        self.restore_booking()
        self.at += .5
        self.assertFalse(self.video("read")["live"], "Deleted room's previous picture is still live")
        self.video("frame", status=409, **self.frame)
        replacement = self.video("start")["lease"]
        self.video("frame", status=409, **self.frame)
        self.assertFalse(self.video("read")["live"])
        self.video("frame", **dict(self.frame, lease=replacement, program="Restored room"))
        self.assertEqual(self.video("read")["program"], "Restored room")

    def test_rolled_back_deletion_preserves_existing_return(self):
        damaged = test_server.studio()
        damaged["shows"].pop(0)
        damaged["shows"][0]["items"].append(dict(key="unknown", qty=1, ordered=0))
        self.assertEqual(self.post(self.key, "save", db=damaged, **self.base)[0], 422)
        self.assertEqual(self.video("read")["program"], "Camera 2")
        self.at += .2
        self.video("frame", **dict(self.frame, program="Camera 4"))
        self.assertEqual(self.video("read")["program"], "Camera 4")


@unittest.skipUnless(test_crew_host.crew_host, "Requires Windows and Crew build dependencies")
class HostPairing(Sandbox):
    def setUp(self):
        super().setUp()
        self.host = test_crew_host.crew_host
        self.desk = self.host.CrewDesk(self.path, "http://127.0.0.1:8793", "")
        test_server.Cases.field(self)

    def pair(self):
        fields = dict(op="pair", show="set", name="Camera", channels=["Video"], days=1)
        return self.desk.run(self.key, fields, "127.0.0.1")

    def test_pairing_storage_failure_leaves_no_active_account_or_assignment(self):
        initial = self.run_as("intercom", show="set")["accounts"]
        with patch.object(self.host, "_protect", side_effect=OSError()), self.assertRaises(server.Problem):
            self.pair()
        self.assertEqual(self.run_as("intercom", show="set")["accounts"], initial)
        with server.connection(self.path) as db:
            for table in ("crew_pairing", "channel_assignment"):
                self.assertEqual(db.execute("SELECT COUNT(*) FROM " + table).fetchone()[0], 0)

    def test_reissue_retains_assignment_and_thread_for_the_same_operator(self):
        pair = self.pair()
        old = json.loads(pair["pairing"])["key"]
        me = self.run_as("login")["user"]["id"]
        server.channel_api(self.path, old, dict(mode="direct", show="set", peer=me,
                                              id="check", text="Camera checked"))
        fields = dict(op="reissue", show="set", id=pair["id"], days=1)
        new = json.loads(self.desk.run(self.key, fields, "127.0.0.1")["pairing"])["key"]
        with self.assertRaises(server.Problem):
            self.run_as("login", old)
        joined = server.channel_api(self.path, new, dict(mode="join", show="set"))
        self.assertEqual(joined["channels"], ["Video"])
        self.assertFalse(joined["whisper"])
        thread = server.channel_api(self.path, new, dict(mode="thread", show="set", peer=me))
        self.assertEqual([message["text"] for message in thread["messages"]], ["Camera checked"])


if __name__ == "__main__":
    unittest.main()
