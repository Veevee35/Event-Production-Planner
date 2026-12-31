"""Cross-desk regressions on a temporary workspace. No installed instance is used."""
import http.client
import json
import shutil
import subprocess
import tempfile
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import server
import test_server


class Sandbox(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "audit.sqlite3"
        self.key = server.init(self.path, "Audit operator")
        self.base = self.run_as("seed", tag="0", db=test_server.studio())

    def run_as(self, action, key=None, **values):
        return server.request(self.path, key or self.key, dict(action=action, **values))

    def account(self, name, role="planner"):
        return self.run_as("grant", name=name, role=role, show="set", days=1)

    def listen(self):
        host = server.ProductionServer(("127.0.0.1", 0), server.Handler)
        self.addCleanup(host.server_close)
        host.database = self.path
        thread = threading.Thread(target=host.serve_forever, args=(.025,), daemon=True)
        thread.start()
        self.addCleanup(thread.join)
        self.addCleanup(host.shutdown)
        self.port = host.server_port

    def post(self, key, action, **fields):
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=15)
        try:
            conn.request("POST", "/api", json.dumps(dict(action=action, **fields)),
                         {"Authorization": "Bearer " + key, "Content-Type": "application/json"})
            with conn.getresponse() as reply:
                return reply.status, json.loads(reply.read())
        finally:
            conn.close()

    def restore_booking(self):
        """Remove the first room and immediately restore its original ID from a backup."""
        code, removed = self.post(self.key, "save", changes=[[["shows"], 0, 1, []]], **self.base)
        self.assertEqual(code, 200)
        self.assertEqual([s["id"] for s in self.run_as("load")["db"]["shows"]], ["other"])
        code, _ = self.post(self.key, "save", db=test_server.studio(), **removed)
        self.assertEqual(code, 200)

    def race(self, clients, perform):
        start = threading.Barrier(len(clients), timeout=15)

        def worker(pair):
            index, client = pair
            start.wait()
            return perform(index, client["key"])

        with ThreadPoolExecutor(max_workers=len(clients)) as pool:
            return list(pool.map(worker, enumerate(clients)))


class Collaboration(Sandbox):
    @unittest.skipUnless(shutil.which("node"), "The desktop proposal calculator requires Node.js")
    def test_fractional_quantity_publishes_the_desks_validated_total(self):
        # A half-cent line extension must round identically in both implementations.
        script = """
        const business = require('../ShowPlanner/business.js');
        const proposal = {...business.blankQuote(), company:'Practice', client:'Venue',
          lines:[{id:'line', name:'Crew', detail:'hours', qty:1.5, price:99.99, tier:0, option:'included'}]};
        business.validate({shows:[{proposal}]});
        const amount = business.prices(proposal)[0].total;
        process.stdout.write(JSON.stringify({proposal, amount}));
        """
        result = json.loads(subprocess.check_output(["node", "-e", script], cwd=Path(__file__).parent,
                                                    text=True, timeout=15))
        self.assertEqual(result["amount"], 149.99)
        self.listen()
        client = self.account("Venue", "client")
        data = test_server.studio()
        data["shows"][0]["proposal"] = result["proposal"]
        saved = self.run_as("save", db=data, **self.base)
        code, reply = self.post(self.key, "publish", audience=client["id"], show="set",
                                design="Practice", tag=saved["tag"], tier=dict(index=0, amount=result["amount"]))
        self.assertEqual(code, 200, f"Desk total {result['amount']} was rejected: {reply.get('error')}")
        packet = self.run_as("packet", client["key"])["packet"]
        self.assertEqual(packet["data"]["amount"], result["amount"])

    @unittest.skipUnless(shutil.which("node"), "The desktop proposal calculator requires Node.js")
    def test_package_rounding_is_per_line_before_tiers_and_selected_upgrades(self):
        script = """
        const biz=require('../ShowPlanner/business.js');
        const lines=[[.5,2.01,'included'],[.5,2.01,'included'],[.01,.49,'selected'],
                     [.01,.51,'selected'],[.5,19.99,'optional']].map(([qty,price,option],i)=>
          ({qty,price,option,name:'Test',tier:-1,id:String(i),detail:''}));
        const proposal={...biz.blankQuote(),lines};
        biz.validate({shows:[{proposal}]});
        const {base,extras,optional,total}=biz.prices(proposal)[0];
        process.stdout.write(JSON.stringify({proposal,base,extras,optional,total}));
        """
        result = json.loads(subprocess.check_output(["node", "-e", script], cwd=Path(__file__).parent,
                                                    text=True, timeout=15))
        self.assertEqual([result[k] for k in ("base","extras","optional","total")], [2.02, .01, 10, 2.03])
        client = self.account("Venue", "client")
        saved = self.run_as("save", changes=[[["shows", 0, "proposal"], result["proposal"]]], **self.base)
        args = dict(audience=client["id"], show="set", design="Practice", tag=saved["tag"])
        for incorrect in (2.02, 2.035, 12.03):
            with self.assertRaises(server.Problem):
                self.run_as("publish", **args, tier=dict(index=0, amount=incorrect))
        self.run_as("publish", **args, tier=dict(index=0, amount=result["total"]))
        self.assertEqual(self.run_as("packet", client["key"])["packet"]["data"]["amount"], 2.03)

    def test_fifteen_desks_conflict_then_retry_from_latest_revision(self):
        self.listen()
        clients = [self.account(f"Desk {i}") for i in range(15)]

        def edits(i):
            cue = dict(id=f"event-{i}", title=f"Call {i}", start="2026-02-03T11:00")
            return [[["shows", 0, "events"], 0, 0, [cue]]]

        results = self.race(clients, lambda i, key: self.post(key, "save", changes=edits(i), **self.base))
        self.assertCountEqual([code for code, _ in results], [200] + [409] * 14)
        winner = next(i for i, (code, _) in enumerate(results) if code == 200)
        saved = self.run_as("load")
        self.assertEqual(saved["tag"], "2")
        self.assertEqual(saved["db"]["shows"][0]["events"], edits(winner)[0][-1])
        # Model the operator reviewing the conflict and resubmitting each distinct event.
        for i, (code, _) in enumerate(results):
            if code == 409:
                key = clients[i]["key"]
                latest = self.run_as("poll", key, delta=1)
                self.assertEqual(self.post(key, "save", changes=edits(i), **latest)[0], 200)
        saved = self.run_as("load")
        self.assertEqual(saved["tag"], "16")
        self.assertCountEqual([row["id"] for row in saved["db"]["shows"][0]["events"]],
                              [f"event-{i}" for i in range(15)])
        self.assertEqual(len(self.run_as("live", op="timeline", show="set")["events"]), 15)
        with server.connection(self.path) as db:
            self.assertEqual(db.execute("PRAGMA integrity_check").fetchone()[0], "ok")

    def test_fifteen_field_devices_retry_without_duplicate_reports(self):
        self.listen()
        crew = [self.account(f"Operator {i}", "technician") for i in range(15)]
        packet = test_server.Cases.field(self)["id"]

        def send(i, key):
            fields = dict(packet=packet, id=f"report-{i}", kind="note", note=f"Line {i} checked")
            return [self.post(key, "reply", **fields) for _ in range(2)]

        for i, receipts in enumerate(self.race(crew, send)):
            self.assertEqual(receipts, [(200, {"accepted": f"report-{i}"})] * 2)
        rows = self.run_as("status", show="set")["inbox"]
        self.assertCountEqual([(r["author"], r["note"]) for r in rows],
                              [(f"Operator {i}", f"Line {i} checked") for i in range(15)])

    def test_changed_field_report_never_gets_success_for_a_different_payload(self):
        self.listen()
        key = self.account("Operator", "technician")["key"]
        fields = dict(packet=test_server.Cases.field(self)["id"], id="same-receipt", kind="note")
        self.assertEqual(self.post(key, "reply", note="Line checked", **fields)[0], 200)
        code, _ = self.post(key, "reply", note="Fault found", **fields)
        self.assertEqual([r["note"] for r in self.run_as("status", show="set")["inbox"]], ["Line checked"])
        self.assertEqual(code, 409, "An unsaved replacement report was acknowledged as received")

    def test_receipts_compare_actual_field_payloads_across_guide_revisions(self):
        key = self.account("Warehouse", "warehouse")["key"]
        old = test_server.Cases.field(self)["id"]
        current = test_server.Cases.field(self)["id"]
        cases = [
            (dict(kind="unit", item="tag", status="checkout"), dict(status="return")),
            (dict(kind="line", item="link", status="Pass", end="link-A"), dict(end="link-B")),
            (dict(kind="line", item="link", status="Pass"), dict(status="Fault")),
            (dict(kind="task", item="task"), dict(item="other")),
            (dict(kind="note", note="Ready", image="data:image/jpeg;base64,/9j/AA=="), dict(image="")),
        ]
        for n, (record, change) in enumerate(cases):
            original = dict(record, id=f"log-{n}", packet=old)
            receipt = self.run_as("reply", key, **original)
            self.assertEqual(self.run_as("reply", key, **original, clientRtt=33), receipt)
            for changed in (change, dict(packet=current), dict(kind="another")):
                with self.assertRaises(server.Problem) as conflict:
                    self.run_as("reply", key, **dict(original, **changed))
                self.assertEqual(conflict.exception.status, 409)
        self.assertEqual(len(self.run_as("status", show="set")["inbox"]), len(cases))

    def test_receipt_retry_cannot_change_a_client_decision(self):
        client = self.account("Venue", "client")
        packet = test_server.Cases.issue(self, client)["id"]
        fields = dict(id="decision", packet=packet, kind="Approved", note="Ready")
        receipt = self.run_as("reply", client["key"], **fields)
        self.assertEqual(self.run_as("reply", client["key"], **fields), receipt)
        with self.assertRaises(server.Problem) as conflict:
            self.run_as("reply", client["key"], **dict(fields, kind="Changes requested"))
        self.assertEqual(conflict.exception.status, 409)
        self.assertEqual(self.run_as("packet", client["key"])["packet"]["stage"], "Approved")

    def test_sixty_four_revision_window_falls_back_to_a_complete_copy(self):
        refs = [self.base]
        for number in range(64):
            refs.append(self.run_as("save", changes=[[["shows", 0, "venue"], f"Hall {number}"]], **refs[-1]))
        latest = self.run_as("load", delta=1, since=refs[0]["ticket"])
        self.assertEqual(latest, self.run_as("load", delta=1))
        self.assertEqual(latest["db"]["shows"][0]["venue"], "Hall 63")
        patch = self.run_as("load", delta=1, since=refs[1]["ticket"])
        self.assertEqual(len(patch["groups"]), 63)
        self.assertEqual(patch["ticket"], refs[-1]["ticket"])
        self.assertEqual(patch["groups"][-1], [[["shows", 0, "venue"], "Hall 63"]])

    def test_parallel_channel_plans_publish_exactly_one_change(self):
        self.listen()
        planners = [self.account(f"Director {i}") for i in range(2)]
        old = self.run_as("intercom", show="set")
        results = self.race(planners, lambda i, key: self.post(
            key, "intercom", op="add", show="set", version=old["version"], name=f"Breakout {i}"))
        self.assertCountEqual([code for code, _ in results], [200, 409])
        winner = next(i for i, (status, _) in enumerate(results) if status == 200)
        new = self.run_as("intercom", show="set")
        self.assertEqual(new["version"], old["version"] + 1)
        self.assertEqual(new["channels"], old["channels"] + [f"Breakout {winner}"])
        self.assertEqual(self.run_as("intercom", show="other")["channels"], old["channels"])

    def test_corrupt_import_rolls_back_booking_cleanup(self):
        key = self.account("Video", "technician")["key"]
        packet = test_server.Cases.field(self)["id"]
        chat = dict(show="set", channel="Video")
        server.channel_api(self.path, key, dict(chat, mode="send", text="Line one", id="one"))
        damaged = test_server.studio()
        damaged["shows"].pop(0)
        damaged["shows"][0]["items"].append(dict(key="unknown", qty=1, ordered=0))
        with self.assertRaises(server.Problem):
            self.run_as("save", **self.base, db=damaged)
        self.assertEqual(self.run_as("poll", delta=1), self.base)
        self.assertEqual(self.run_as("packet", key)["packet"]["id"], packet)
        history = server.channel_api(self.path, key, dict(chat, mode="join"))["messages"]
        self.assertEqual([item["text"] for item in history], ["Line one"])


if __name__ == "__main__":
    unittest.main()
