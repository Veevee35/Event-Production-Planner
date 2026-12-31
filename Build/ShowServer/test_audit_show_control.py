"""Lifecycle tests for a synthetic show, simulated devices and the actual room summary."""
import json
from pathlib import Path
import shutil
import subprocess
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import hardware64
import server
import test_server
from test_audit_collaboration import Sandbox


class ShowControl(Sandbox):
    def setUp(self):
        super().setUp()
        self.revision = self.serial = 0

    def live(self, op, **fields):
        self.serial += 1
        args = dict(show="set", nonce=f"audit-{self.serial}", version=self.revision)
        result = self.run_as("live", op=op, **dict(args, **fields))
        self.revision = result.get("version", self.revision)
        return result.get("board", result)

    def start_cue(self, seconds):
        self.live("add", cues=[dict(title="Introduction", departments=["Stage"],
                                    speaker="Speaker 1", seconds=seconds)])
        self.live("call", phase="Standby")
        running = self.live("call", phase="Go")
        self.assertEqual(running["air"]["id"], running["current"]["id"])

    def cancel_running(self):
        self.live("call", phase="Hold")
        board = self.live("call", phase="Cancel")
        self.assertEqual(board["current"]["phase"], "Cancel")
        self.assertIsNone(board.get("air"), "Cancelled cue is still marked on stage")
        self.assertIsNone(self.live("rooms", rooms=["set"])["rooms"][0]["air"])
        return board

    def test_cancel_segment_clears_its_timer(self):
        self.start_cue(60)
        self.assertIsNone(self.cancel_running()["clock"])

    def test_cancel_untimed_cue_clears_on_stage(self):
        self.start_cue(0)
        self.cancel_running()

    def test_cancel_segment_with_manual_clock_preserves_only_the_manual_clock(self):
        self.start_cue(60)
        manual = self.live("clock", mode="start", seconds=300)["clock"]
        self.assertEqual(self.cancel_running()["clock"], manual)

    def test_another_standby_does_not_cancel_the_on_stage_segment(self):
        self.start_cue(60)
        added = self.live("add", cues=[dict(title="Closing", departments=["Stage"])])
        self.live("call", phase="Standby")
        cancelled = self.live("call", phase="Cancel")
        self.assertEqual(cancelled["air"], added["air"])
        self.assertEqual(cancelled["clock"], added["clock"])

    def test_clearing_optional_mic_at_a_checkpoint_does_not_release_the_pack(self):
        self.live("visit", name="Speaker 1", stage="Mic fitted", mic="RF 02")
        try:
            self.live("visit", name="Speaker 1", stage="On stage", mic="")
        except server.Problem as problem:
            # Rejecting an accidental blank on a fitted presenter is also safe.
            self.assertIn(problem.status, (409, 422))
        with self.assertRaises(server.Problem, msg="Two presenters can be handed the same unreturned pack"):
            self.live("visit", name="Speaker 2", stage="Mic fitted", mic="rf 02")
        self.live("visit", name="Speaker 1", stage="Mic returned", mic="RF 02")
        board = self.live("visit", name="Speaker 2", stage="Mic fitted", mic="RF 02")
        self.assertEqual(board["presenters"][-1]["mic"], "RF 02")

    def test_returning_a_pack_does_not_reassign_it_on_the_next_visit(self):
        self.live("visit", name="Caller", stage="Mic fitted", mic="RF 01")
        board = self.live("visit", name="Caller", stage="Mic returned", mic="")
        self.assertEqual(board["presenters"][0]["history"][-1]["mic"], "RF 01")
        self.live("visit", name="Presenter", stage="Mic fitted", mic="RF 01")
        board = self.live("visit", name="Caller", stage="Arrived", mic="")
        self.assertEqual(board["presenters"][0]["mic"], "")

    def test_deleted_then_restored_show_discards_pending_switcher_command(self):
        # Model 500 ms of server time on loopback. No device or bridge is opened.
        self.listen()
        clock = SimpleNamespace(monotonic=lambda: 100., time=time.time)
        bridge = dict(slot="Bridge", sid="audit-bridge-01")
        pulse = dict(bridge, task="pulse", status=dict(pgm=1, pvw=2, connected=True,
                                                       writable=True, simulated=True))
        with patch.object(hardware64, "time", clock):
            previous = self.live("hardware", **pulse)["bookingEpoch"]
            try:
                queued = self.live("hardware", **bridge, task="send", pgm=1, pvw=2, button="Cut")
                self.assertTrue(queued["queued"])
                self.restore_booking()
                clock.monotonic = lambda: 100.5
                self.assertEqual(self.live("hardware")["slots"], {})
                fresh = self.live("hardware", **pulse)
                self.assertNotIn("action", fresh,
                                 "A pending Cut survived deletion and restoration of the booking")
                self.assertNotEqual(previous, fresh["bookingEpoch"])
                command = dict(bridge, task="send", pgm=1, pvw=2, button="Cut")
                with self.assertRaises(server.Problem) as stale:
                    self.live("hardware", **command, bookingEpoch=previous)
                self.assertEqual(stale.exception.status, 409)
                with self.assertRaises(server.Problem):
                    self.live("hardware", task="pulse", slot="Surface", sid="operator-desk-1",
                              status={}, bookingEpoch=previous)
                self.assertNotIn("action", self.live("hardware", **pulse))
                self.live("hardware", **command, bookingEpoch=fresh["bookingEpoch"])
                self.assertEqual(self.live("hardware", **pulse)["action"]["button"], "Cut")
            finally:
                self.live("hardware", task="leave", **bridge)

    def test_show_lock_ends_in_flight_layout_lease(self):
        obj = dict(project="hall", window="desk", id="screen", pose=[0] * 6)
        self.live("claim", version=0, **obj)
        self.run_as("studio", op="lock", show="set", locked=True, reason="Ready for show")
        with self.assertRaises(server.Problem) as locked:
            self.live("move", version=1, **obj)
        self.assertEqual(locked.exception.status, 423)
        self.run_as("studio", op="lock", show="set", locked=False, reason="Strike")
        with self.assertRaises(server.Problem) as stale:
            self.live("move", version=1, **obj)
        self.assertEqual(stale.exception.status, 409)
        self.assertTrue(self.live("claim", version=1, **obj)["object"]["mine"])

    @unittest.skipUnless(shutil.which("node"), "The desk-side room summary requires Node.js")
    def test_equipment_conflict_survives_identical_booking_names(self):
        # Serialize the server's actual multi-room payload into the shipped desktop function.
        script = """
        const {roomReview} = require('../ShowPlanner/live-ui.js');
        const input = JSON.parse(require('node:fs').readFileSync(0, 'utf8'));
        process.stdout.write(JSON.stringify(roomReview(input, 0).conflicts));
        """
        data = test_server.studio()
        for row in data["shows"]:
            row.update(start="2026-03-02T14:00", end="2026-03-02T16:00",
                       items=[dict(key="led", qty=1, ordered=0)])
        data["stock"][0]["name"] = "LED processor"

        def shortages():
            self.run_as("save", tag=self.run_as("poll")["tag"], db=data)
            rooms = self.live("rooms", rooms=["set", "other"])
            out = subprocess.check_output(["node", "-e", script], cwd=Path(__file__).parent,
                                          input=json.dumps(rooms), text=True, timeout=15)
            rows = json.loads(out)
            if data["shows"][0]["name"] == data["shows"][1]["name"]:
                self.assertEqual([r["rooms"] for r in rows], [["Practice stage (set)", "Practice stage (other)"]])
            return [(r["name"], r["qty"], r["need"]) for r in rows]

        self.assertEqual(shortages(), [("LED processor", 2, 1)])
        data["shows"][1]["name"] = data["shows"][0]["name"]
        self.assertEqual(shortages(), [("LED processor", 2, 1)])


if __name__ == "__main__":
    unittest.main()
