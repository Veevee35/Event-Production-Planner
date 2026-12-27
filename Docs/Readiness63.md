# Production readiness and web companion in 6.3.0

Update the desktop apps and the complete server kit together. Back up the database and preserve outstanding edits. Stop the old server before starting the matching version. Follow README.md and [the server guide](Resilience.md) to configure HTTPS, separate user keys and backups. Reload the web pages.

## Check the connected stations

Sign in as an administrator. Open **Show Operations > Project & sync > Production server > Live server dashboard**, or open **Workstations** in the mobile companion. Each open view reports about every six seconds with a temporary ID. A workstation can have more than one view. Reports expire after 90 seconds and are held in memory. A disconnected station may be absent. Compare the list with the crew roster.

**Review** can indicate a report older than 20 seconds, a build mismatch, an outstanding sync, a missing published file, a round trip over 250 ms, CPU above 85% or free memory below 512 MiB. Inspect the affected view and complete its sync or media verification. Avoid overwriting pending work. Windows reports the process CPU and RAM, available memory, processor, graphics adapter, frame rate and GPU frame time where available. Dashes mean unavailable. File counts apply to a joined design and its published files. Names of local files are excluded from the heartbeat.

## Work from a phone or tablet

Open the normal Production Server HTTPS address with the device on the crew network. Sign in with a separate planner or administrator key. Select a booking and check **Schedule**. Use **Inventory** to filter the booking's requirements and review quantities. **Drawing** uses the latest current drawing issued for the field. Change the projection and compare with the drawing at the installation. Use the Windows design desk for layout edits.

The **Show caller** controls affect the shared booking. Agree on one caller before using them. Confirm listening and microphone routing with a second operator in Crew channels. Administrators also see Workstations. Technician, warehouse and client keys retain their existing field or review access. Sign out of shared devices when finished.

## Schedule a rehearsal

Extract the full server kit to a test computer. Run in that directory with Python. The simulator creates disposable services on loopback. It does not take a live host or a production access key.

```text
python soak63.py --users 15 25 50 100 --seconds 60 --mics 3 --output Rehearsals
python soak63.py --users 15 --seconds 43200 --mics 15 --at 2027-02-15T21:30 --cycles 2 --repeat-hours 24 --output Overnight
```

The first example starts immediately. Change the second example to a future local time. Keep the process open and the computer awake. Each cycle runs the sizes in sequence. The test mixes voice, group text, field retries, workspace saves, shared cable revisions and verified media transfers. It omits some upstream voice frames, disconnects a station and restarts the test service after draining connections. It checks that acknowledged edits survive and reconnects all stations.

Open each HTML summary. Check the delivery counts, missed 20 ms intervals and reconnects. The Series JSON adds design edits, bytes transferred, restart time and regressions. To compare performance, add `--baseline Rehearsals/Series-EXAMPLE.json --threshold 25` using the real file name. A baseline needs a previous passing run with the same users, microphones and duration. Otherwise, a later cycle uses the preceding one. An unmatched baseline cannot demonstrate improvement. A failed check or a rise beyond the threshold in 95th-percentile voice, text or API time gives a nonzero exit code. Repeat with real devices and venue traffic before relying on the results.

## Add a second gateway

Start with the two-worker setup in [Resilience.md](Resilience.md). The second gateway supplies another way to reach the currently leased worker. The witness remains the sole write authority. On the witness generate a **separate** gateway key, keep it private and transfer it only to the additional gateway. Add the gateway option when starting the witness.

```text
python server.py pair --token-file gateway.key
python server.py witness --db witness.sqlite3 --token-file workers.key --gateway-token gateway.key --bind 10.15.0.10 --port 8792 --public-port 8791 --node-a 10.15.0.11:8793 --node-b 10.15.0.12:8793 --cert witness.pem --key witness-key.pem
```

Keep the original worker configuration. Allow the extra gateway to reach witness control on 8792 and worker listeners on 8793. On the additional gateway, substitute actual addresses, the witness DNS name and its trusted certificate authority.

```text
python gateway63.py serve --bind 10.15.0.13 --port 8791 --witness https://witness.example.invalid:8792 --ca trusted-ca.pem --gateway-token gateway.key --node-a 10.15.0.11:8793 --node-b 10.15.0.12:8793
```

Arrange endpoint switching using your network's load balancer, floating address or an operator change to the alternate endpoint. Worker certificates must cover the client name used on each path. Rehearse a listener outage with a disposable booking. Read a known cue, save an edit through the alternate address and verify the revision from another desk. Test voice again. A failed witness stops routing when the grant expires.

## Recover a lost witness offline

Restore the original witness first if possible. If rebuilding, stop all writers, workers and gateways. Isolate the old authority and prevent it from restarting. Preserve offline copies and any matching SQLite journals including WAL files. Use local copies of stopped cluster databases with cluster metadata intact. A standalone backup has different restore instructions in Resilience.md.

```text
python gateway63.py compare worker-a.sqlite3 worker-b.sqlite3 witness.sqlite3
python gateway63.py recover worker-a.sqlite3 worker-b.sqlite3 witness.sqlite3 --out recovered.sqlite3 --sequence 71 --old-site-fenced
```

Use all available candidates and replace 71 with the reviewed highest sequence. Compare against the last known acknowledged work. A missing newer copy can mean lost changes. Stop if the histories disagree or the old site can still write. The flag confirms operator isolation. It cannot perform network isolation. Recovery checks database integrity, cluster identity, locks and the highest supplied sequence, then creates a new witness file at an unused path. Start one witness using that file with new private tokens, rebuild both workers on fresh paths and reconnect the gateways. Verify the last saved show, crew keys, drawings and messages before reopening for edits.
