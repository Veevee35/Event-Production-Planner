# Crew, signal and shared-folder trials

Use the [QA prerequisites](README.md) on a Windows test workstation. From the repository root, run the three software checks with

```powershell
python -B Build/QA/run.py field
```

The runner writes one log per trial and a results file under the printed directory. The default trials use synthetic data and disposable local services. The signal test opens no output devices. A passing local run covers software behavior only. Keep the following equipment checks separate in the acceptance record.

## Fifteen desks through a worker change

`failover.py` starts a TLS gateway, witness and two workers on loopback. Fifteen authenticated WebSocket clients join, seven Whisper pairs exchange distinct frames and private messages, and one desk listens on every channel. Unexpected audio or text fails the test. A final booking edit is acknowledged before the active worker stops. The test waits for promotion, checks that the old sockets closed, compares the recovered revision and ticket, reconnects all desks with empty talk and listen routes, then repeats the calls. It verifies both sets of private messages and a fresh write through the same gateway.

The log separates a direct standby response with HTTP 503 and Retry-After from missing gateway replies during the lease gap. The probes only poll. A timeout or aborted connection does not establish whether a write was accepted. Check its receipt and destination before retrying. The recovery timer ends when a load succeeds. It excludes client rejoin and audio playback.

For physical acceptance, record the build, network layout, planned show length and client list. Use a private practice deployment with synthetic accounts.

1. Follow the [distributed rehearsal](../../Docs/Reliability64.md) with 15 stations spread over wired and Wi-Fi runners. Set `--seconds` to the planned show length. Retain results.json and results.html. This exercises the network against one practice service.
2. Separately set up a [disposable cluster](../../Docs/Resilience.md) and [paired gateways](../../Docs/Comms65.md). Join 15 actual endpoints. Check simultaneous calls with seven pairs using different spoken identifiers. The remaining listener must hear no private calls.
3. Record the last saved revision. Stop just the active practice worker while calls are open. Record the time to a successful load and to the last rejoin. Check the revision, pending edits, restored messages and muted microphones before resuming. Repeat the isolation check, then exercise an Android endpoint through background, screen lock and reconnect.
4. Measure headset delay at capture and playback on the tested devices. Record traffic loss, unreachable intervals, HTTP refusals and any audible leakage separately. Stop on cross-talk, unexpected transmission, a missing acknowledged edit or two writable leaders.

## Isolated signal bench

`signal-bench.cjs` checks simulated ATEM buses, stale commands, write permission, tally, Companion state, OSC button decoding, paired player readiness, interrupted MIDI and LTC input, NDI sender disappearance and recovery, duplicate display labels, locks, old confirmations and camera cuts. The browser controls use a simulated room bridge. For Art-Net loopback and the packaged rendered checks, run the [native group](README.md) on a configured Development package.

Before connecting real outputs, isolate all test equipment from production and use only test patterns, a monitor or a packet capture as destinations. Record which device and destination received every command. Never connect the rehearsal to the venue's active feed or live fixtures.

| Equipment | Check on the isolated rig | Pass condition |
| --- | --- | --- |
| NDI and Spout | Use different labeled patterns for two sources. Stop and restart one source. | Only the selected destination changes. Confirm actual return video, loss indication and recovery. |
| ATEM, OSC and Companion | Start read-only. Try the wrong M/E, change preview after confirmation, then issue one fresh armed cut and disarm. | No unintended switch. Actual program matches tally, one press causes one action and disarm blocks subsequent commands. |
| Art-Net | Use an isolated packet receiver. Check two universes, blackout, stop and restart. | Expected addresses and levels only. Confirm blackout packets, then silence until rearmed. |
| MIDI and LTC | Compare known labels, interrupt input and restart the source. | No false cue during loss. The display returns to the reference after sync. |
| Camera and gamepad | Preview a labeled shot, unplug while moving and reconnect. | No unintended program change or sustained movement. Confirm fresh input and deliberate cut. |

## Shared-folder recovery

`shared-recovery.cjs` runs two independent Node clients with the production Planner merge code. A Python helper models the native file protocol using an exclusive Win32 lock, revision tags, a flushed temporary file, a backup and a write-through replacement. One client saves from a stale revision. The test expects independent changes to merge, conflicting edits to stop and the peer's explicit export to preserve its own copy. It then exits a disposable writer halfway through a temporary file while the other client checks the lock. A fresh process must load the previous revision, verify the backup, ignore the partial file and save successfully.

For a two-PC run, use the same source and QA dependencies on both machines. Choose an existing empty, access-controlled disposable SMB folder on the test server. On PC A, replace the example UNC path and run

```powershell
node Build/QA/shared-recovery.cjs --host "\\lab-server\disposable"
```

PC A creates a unique trial directory. Within three minutes, run the printed `--peer` command on PC B against that exact directory. Both commands must exit successfully. The host leaves the test files for review on the share. Keep the final trial file, backup, peer export, interrupted temporary file and console results together.

The helper exercises the actual filesystem and a modeled writer. The desktop file dialog and native serialization still require a separate packaged-app check. Use a new disposable workspace in Team sync on both PCs. Repeat independent edits and a same-field conflict. Export the conflicted working copy before reload. Interrupt a test write by disconnecting only the writer from the disposable share. Reconnect and reopen from both PCs. Verify that the file is a complete revision, every acknowledged edit survived, the exported copy still opens and a fresh save succeeds. A run that never interrupted an in-flight write is inconclusive.
