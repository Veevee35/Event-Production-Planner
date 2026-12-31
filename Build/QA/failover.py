"""Run 15 WSS clients through production gateway failover on disposable loopback nodes."""
from collections import Counter
from contextlib import closing
from http.client import HTTPSConnection, HTTPException
import json
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time
from types import SimpleNamespace

from loopback import certificate

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "ShowServer"))


def exercise(radio, accounts, phase):
    crew = []
    for account in accounts:
        client = radio.connect(key=account["key"], direct=True)
        radio.assertEqual(client.identity, account["id"])
        radio.assertTrue(client.ready["direct"])
        radio.assertFalse(client.members[-1]["talk"])
        radio.assertFalse(client.members[-1]["listen"])
        for other in crew:
            other.expect("roster")
        crew.append(client)
    listener = crew[-1]
    radio.assertEqual(len(listener.members), 15)
    listener.route(crew, listen=listener.ready["channels"], talk=listener.ready["channels"])
    pairs = []
    for index in range(0, 14, 2):
        a, b = crew[index:index+2]
        call = radio.invite(a, b)
        radio.accept(a, b, call)
        pairs.append((a, b, call))
    radio.assertEqual(len({call for _, _, call in pairs}), 7)

    # Keep all calls open together. Every source, phase and frame is distinguishable.
    for frame in range(12):
        data = {p: bytes((phase, index, frame, 0)) * 160 for index, p in enumerate(crew)}
        listener.speak(data[listener])
        for a, b, call in pairs:
            a.whisper(call, data[a])
            b.whisper(call, data[b])
        for a, b, _ in pairs:
            a.hear(b, data[b])
            b.hear(a, data[a])
    for index, (a, b, call) in enumerate(pairs):
        text = f"private-{index}-{phase}"
        a.send("direct", peer=b.identity, id=f"trial-{phase}", text=text)
        sent = a.expect("direct")["message"]
        radio.assertEqual(sent["text"], text)
        radio.assertEqual(b.expect("direct")["message"], sent)
        if phase == 2:
            b.send("whisper", op="end", call=call)
            radio.ended(call, "Call ended", a, b)
    for client in crew:
        client.barrier()  # Fail on any unexpected voice or text, including the all-channel listener.
    return crew


def probe(cluster, endpoint):
    with closing(HTTPSConnection(*endpoint.server_address, timeout=1, context=cluster.ca)) as conn:
        conn.request("POST", "/api", '{"action":"poll"}',
                     {"Content-Type": "application/json", "Authorization": "Bearer " + cluster.key})
        response = conn.getresponse()
        payload = json.loads(response.read())
        if response.status == 503:
            cluster.assertTrue(payload["error"])
            cluster.assertEqual(response.getheader("Retry-After"), "1")
        else:
            cluster.assertEqual(response.status, 200)
            cluster.assertIn("tag", payload)
        return str(response.status)


def trial():
    # Import only after the ephemeral CA is configured. The WSS client caches it.
    import server
    from test_channels import Channels
    from test_resilience import ClusterTests, studio

    cluster, radio = ClusterTests(), Channels()
    probes = Counter()
    try:
        cluster.setUp()
        radio.httpd = SimpleNamespace(server_port=cluster.front.server_address[1])
        cluster.assertEqual(probe(cluster, cluster.hosts["b"]), "503")
        version = cluster.api("seed", tag="0", db=studio())
        accounts = [cluster.api("grant", role="planner", name=f"Desk {i}", days=1, show="set")
                    for i in range(15)]
        original = exercise(radio, accounts, 1)
        changes = [[["shows", 0, "name"], "Last acknowledged cue"]]
        version = cluster.api("save", **version, changes=changes)
        cluster.assertEqual(cluster.api("health")["cluster"]["node"], "a")
        standby = cluster.workers["b"]
        cluster.wait(lambda: standby.sequence == cluster.witness.seq)

        started = time.monotonic()
        cluster.workers["a"].close()
        cluster.hosts["a"].shutdown()
        while not standby.ready() and time.monotonic() - started < 10:
            try:
                probes[probe(cluster, cluster.front)] += 1
            except (OSError, HTTPException) as error:
                # During the lease gap the TLS relay may have no upstream. A
                # missing reply is distinct from a confirmed retryable refusal.
                probes[type(error).__name__] += 1
            time.sleep(.1)
        cluster.assertTrue(standby.ready(), probes)
        recovered = cluster.api("load", delta=1)
        elapsed = time.monotonic() - started
        cluster.assertLess(elapsed, 10)
        for field in ("tag", "ticket"):
            cluster.assertEqual(recovered[field], version[field])
        cluster.assertEqual(recovered["db"]["shows"][0]["name"], "Last acknowledged cue")
        cluster.assertEqual(cluster.api("health")["cluster"]["node"], "b")
        for client in original:
            client.sock.settimeout(2)
            try:
                # The gateway must drop the old WSS session when its leader
                # loses the lease. A live socket would time out here.
                client.file.read()
            except ConnectionResetError:
                pass
        radio.doCleanups()
        exercise(radio, accounts, 2)
        for index in range(7):
            a, b = accounts[2*index:2*index+2]
            history = server.channel_api(standby.path, b["key"],
                                         dict(mode="thread", show="set", peer=a["id"]))
            cluster.assertEqual([m["text"] for m in history["messages"]],
                                [f"private-{index}-1", f"private-{index}-2"])
        cluster.api("save", **version, changes=[[["shows", 0, "name"], "Resume"]])
        cluster.assertEqual(cluster.api("load")["db"]["shows"][0]["name"], "Resume")
        print(json.dumps({"loopback": True, "reconnected": 15, "whisper_pairs": 7,
                          "matched_private_audio_frames": 336, "private_messages": 14,
                          "direct_standby_status": 503, "gateway_during_outage": probes,
                          "seconds_to_recovered_load": round(elapsed, 3)}))
    finally:
        radio.doCleanups()
        cluster.doCleanups()


if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        os.environ.update(certificate(Path(tmp)))
        trial()
