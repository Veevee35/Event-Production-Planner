# Planner server resilience in 6.1.0

## Monitor an active show

Sign in with an administrator key under **Show Operations > Project & sync > Production server**. Expand **Live server dashboard**. It refreshes every two seconds while open. The account list includes recent HTTP activity within 30 seconds and active intercom connections. A single account may appear on several bookings. Use one key per person. The dashboard does not show private call partners, messages or credentials.

- **Desk round trip** measures the current dashboard request. Per-account round trips are client-reported by 6.1 desks and field pages. A blank reading means no recent measurement. Check the affected device or access point if only one desk lags.
- **API and database p95** show the 95th percentile of recent server work, including time waiting for an exclusive writer. The monitor retains at most 4,096 recent operation samples across the last minute. Review pending writers and database journal size if save times rise together.
- **Inbound and outbound** estimate traffic at the app layer. Allow additional capacity for TLS, network overhead, retransmissions and cluster replication. CPU percentage is the server process share of logical processors. RAM is process resident memory.
- **Intercom queues and dropped packets** help identify slow consumers. Dropped voice packets count since process startup. Recheck headsets, bandwidth and Wi-Fi coverage before relying on cue calls.
- **Worker status** displays the active node, cluster sequence, last commit latency and the peer's last reported lag. During setup wait for the peer to report online with zero lag, then rehearse a takeover.

## Continue working when disconnected

After the first successful sign-in, keep the desk open if the network drops. Continue editing Operations as usual. After a failed save, the desk seals the latest unsent workspace and its original revision in a private recovery slot under the Windows account's settings folder. The local bridge receives ciphertext. The access key stays in memory. The desk shows **Offline / draft saved** when the recovery copy is on disk. If it shows **memory only**, export a working copy before closing. Encryption requires the desktop's secure context. A draft over 67 MB before encryption or a disk error can prevent storage.

The desk probes every two seconds after a connection failure and retries when an operator has finished editing. A lost acknowledgment, remote change and competing write use the same three-way merge as online edits. Two edits to the same field stop for review. Choose **Export working copy** before reloading the shared version. Reapply the disputed changes deliberately. A server reset or a different revision ticket can require the same review.

If Planner was closed, sign in online from the same Windows account with the original server address and key to reopen a sealed draft. A second window cannot overwrite another window's newer recovery slot. **Reload saved copy** explicitly discards pending edits. If a key expires, replace it in the still-open desk. A different key cannot open an old sealed draft after restart.

Field users can leave unsent reports in the existing browser queue. Reports retry automatically after transport failure while the page is open, even when Wi-Fi stays connected during a worker switch. The server checks report IDs to avoid duplicates. Verify rejected reports in the queue. A live cue, microphone transmission, message, account change or client decision is never replayed by the Operations draft system.

## Optional automatic worker failover

Use three independently powered machines on a managed private network. The optional topology keeps one stable client endpoint. The witness hosts the authoritative database and a TCP gateway. Two workers hold separate local database copies. Never place a running SQLite database on SMB or cloud-synced storage.

| Machine | Example address | Purpose |
| --- | --- | --- |
| Witness | 10.15.0.10 | Public crew endpoint on 8791 and private worker control on 8792 |
| Worker A | 10.15.0.11 | Application service on 8793 |
| Worker B | 10.15.0.12 | Application service on 8793 |

For this example, both `planner.example.invalid` and `witness.example.invalid` resolve to the witness. Substitute your internal DNS names. Each worker needs a valid TLS certificate for the shared Planner name. The gateway forwards encrypted traffic directly to the active worker. The witness control certificate must match the witness name. Restrict 8792 to the two workers and 8793 on both workers to the witness. Keep private files readable only by service administrators and the relevant service account. Do not expose any port publicly.

### Start the witness

Extract the same complete kit on all three machines. Start from the server kit folder in each command window. Stop an existing standalone service first. Preserve a verified backup and use the backed-up database to provision the witness under a new path.

```text
python server.py backup --db operations.sqlite3 --out witness.sqlite3
python server.py pair --token-file workers.key
```

For a fresh installation use `python server.py init --db witness.sqlite3` instead of the backup command. Store the initial administrator key privately. Generate the worker token once. Copy that file privately to each worker. It grants full replica access and must stay out of client installations, screenshots, repositories and shared folders.

```text
python server.py witness --db witness.sqlite3 --token-file workers.key --bind 10.15.0.10 --port 8792 --public-port 8791 --node-a 10.15.0.11:8793 --node-b 10.15.0.12:8793 --cert witness.pem --key witness-key.pem
```

### Start both workers

On A, choose a fresh local replica path and run the following command.

```text
python server.py serve --db worker-a.sqlite3 --node a --witness https://witness.example.invalid:8792 --token-file workers.key --bind 10.15.0.11 --port 8793 --cert planner-a.pem --key planner-a-key.pem
```

On B, use that worker's own paths, address and node ID.

```text
python server.py serve --db worker-b.sqlite3 --node b --witness https://witness.example.invalid:8792 --token-file workers.key --bind 10.15.0.12 --port 8793 --cert planner-b.pem --key planner-b-key.pem
```

If the internal CA is unavailable to Python, supply `--ca trusted-ca.pem` to both workers. Never disable certificate verification. The initial snapshot can take time for a large database. Keep the witness and both worker processes running. Connect every desk and field page to the same address, `https://planner.example.invalid:8791`. Never start an independent server on a worker copy.

### Understand the limits

The first up-to-date worker receives a four-second renewable lease. Each successful write is committed at the witness and locally before acknowledgment. The other worker follows the ordered change log automatically. A worker behind the available history downloads a new snapshot. A disconnected worker cannot commit. A single-worker outage allows the surviving worker to continue serving and writing. A recovered worker rejoins as standby without displacing a healthy leader.

The witness is the sole authority. [Readiness63.md](Readiness63.md) covers an alternate listener and operator-led offline recovery. A witness outage or loss of both workers pauses service. Restore the same witness and database first. Pending desk work remains on the client. A single witness protects against worker failures only. It does not replace backups, network redundancy or backup show communications. If listening returns automatically, verify the routes and deliberately reopen your mic. Restart private calls separately. Acknowledged data persists, but a call in progress is interrupted. If an action lost its confirmation, check the saved state before resubmitting it.

Take backups from the witness with `python server.py backup --db witness.sqlite3 --out isolated-copy.sqlite3`. The command removes cluster metadata from the new copy. Rehearse restoring on a disconnected test system. To upgrade a cluster, stop all three services after saving and reviewing queued work, preserve a separate backup, then update the witness and both workers together. Use a new witness and fresh worker paths when restoring an earlier snapshot.

## Rehearsal results

A Windows loopback run used temporary databases, separate account keys, synthetic 20 ms microphone frames, verified TLS and a 573,201-byte workspace. Each stage ran for 30 seconds with 60 saves, active field reports and crew text. All speakers transmitted continuously. Every expected audio and group text delivery arrived once, and the final revision, report counts and SQLite integrity checks passed.

| Users | Voice routing | Audio deliveries | Audio relay p95 | Group text p95 | API p95 |
| ---: | --- | ---: | ---: | ---: | ---: |
| 15 | All users on three overlapping channels | 315,000 | 5.6 ms | 32.6 ms | 31.8 ms |
| 25 | Six departments plus director on all | 180,000 | 10.3 ms | 127.9 ms | 51.0 ms |
| 50 | Six departments plus director on all | 675,000 | 50.5 ms | 326.7 ms | 131.0 ms |

The two larger stages used department routing. Full all-to-all voice capacity at 25 or 50 users remains unverified. These timings exclude headset, playback buffer and venue network delays. The 50-user chat delay is significant. Use voice for cues. Test the venue and longest expected session separately.

A separate TLS rehearsal started the witness and two worker processes on one computer. Abruptly stopping the active test process returned a healthy response on the same front-end address in 4.34 seconds. A committed edit survived. The standby wrote during the outage and the old worker rejoined. Another test verified private messages, channel history, crew stations, stale-writer rejection and an out-of-date replica.

Fifteen simulated desks saved independent changes to a 190,356-byte workspace in 4.52 seconds, merging 52 stale attempts. Lost acknowledgments, competing same-field edits, key replacement, continued offline editing, automatic replay and restart recovery were checked using the real HTTP API, browser scripts and a simulated native storage bridge. Real headsets, separate machines, a 12-hour soak and failure of a venue network still require on-site verification.

### Repeat the tests from a source checkout

Use Node.js with ws and jsdom installed and Python 3.10 or newer. Set PLANNER_TEST_CERT, PLANNER_TEST_KEY and NODE_EXTRA_CA_CERTS to suitable temporary certificate and key paths. Use a certificate valid for localhost and 127.0.0.1. PLANNER_ROUNDS=60 selects 30 seconds per stage. PLANNER_CYCLES repeats the three isolated stages. PLANNER_MATRIX=all explicitly exercises overlapping all-call voice at every size and can require substantially more bandwidth.

```text
python -B -m unittest discover -s Build/ShowServer
node Build/ShowServer/test_sync.cjs
node Build/ShowServer/test_desk.cjs
node Build/ShowServer/test_scale.cjs
```
