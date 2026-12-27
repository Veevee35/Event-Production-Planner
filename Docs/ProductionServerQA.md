# Production Server verification for 6.3.0

December 27, 2026 · Windows x64 · [Previous report for 6.2.0](https://github.com/Veevee35/Event-Production-Planner/blob/1c73db50ca25a5da08a465b0011eada7e803a9ae/Docs/ProductionServerQA.md)

## What the 15-user results support

On a single Windows computer, all 15 simulated stations transmitted while the test saved workspace revisions, submitted reports and exchanged text. Each of 22,500 all-call frames reached the 14 other stations once, including recipients on overlapping channels. All 315,000 deliveries arrived. The 95th-percentile voice relay time was 2.9 ms. This measures software delivery on loopback. It excludes microphone capture, acoustic delay, playout buffering, Wi-Fi, external switches and physical controllers.

## Encrypted traffic through the extracted server kit

The tests used local TLS, WebSockets, a 573,201-byte workspace and 60 rounds of edits over approximately 30 seconds per run. Times are 95th percentiles. The archive matched the Development, Shipping and staged installer copies.

| Routing | Audio deliveries | Group text deliveries | Audio | Group text | API |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15 users, overlapping all-call | 315,000 | 3,375 | 2.9 ms | 29.3 ms | 25.3 ms |
| 15 users, seven simultaneous Whisper calls | 21,000 | 3,375 | 2.4 ms | 30.3 ms | 26.4 ms |
| 25 users, departments and director | 180,000 | 9,375 | 11.0 ms | 104.6 ms | 43.2 ms |

The Whisper test checked the recipient, mic state after hang-up and 140 private messages. Private text took 31.5 ms at the 95th percentile. The department run used a different routing plan. Repeat with the actual show assignments before increasing the crew size.

## Extended workload and restart

The local simulator ran for 180 seconds of active traffic with 15 users and 15 microphone streams. The sender deliberately omitted 1,318 upstream frames at the 1% setting. The generator missed zero send intervals. All 427,896 expected routed voice deliveries and 2,745 text deliveries arrived. The 95th percentiles were 6.1 ms for audio, 87.5 ms for text and 40.9 ms for HTTP.

The simulator completed 184 workspace saves, 183 design edits, 183 unique field reports and 23 MiB of combined media transfers. Database and revision checks passed. The interrupted client rejoined in 13.5 ms. A separate controlled restart drained connections, reopened the temporary database on a new port, rejoined the stations and checked saved revisions in 265.4 ms. This test uses local HTTP and reduced routing. Simulated sender loss excludes the omitted frames from the expected delivery count.

### Short scaling checks

These eight-second local runs used three microphones at each size, a temporary database and one controlled restart. Each passed its delivery and database checks. Latency rose with larger rooms. A short run at 100 clients offers no assurance for a full show or 100 open mics.

| Stations | Voice p95 | Group text p95 | Restart and rejoin |
| ---: | ---: | ---: | ---: |
| 15 | 3.2 ms | 79.2 ms | 135.1 ms |
| 25 | 8.0 ms | 109.1 ms | 203.1 ms |
| 50 | 16.9 ms | 92.8 ms | 492.2 ms |
| 100 | 58.0 ms | 126.5 ms | 1,922.5 ms |

## Recovery and application checks

- The standby served through the stable gateway 4.38 seconds after the active test worker was terminated. The controlled promotion took 4.05 seconds and preserved acknowledged edits. Both workers and the witness ran on one machine.
- After the main listener stopped, the secondary gateway served a read and a save. An independent endpoint switch is required. The witness is still required for writes. Offline recovery rejected an older requested sequence, mixed clusters and a running service database.
- 80 server tests, 367 JavaScript tests, 62 packaged Development checks and six isolated mail checks passed. The packaged Unreal test also verified native workstation telemetry, a 22-actor capture, restore, stale edit protection, locks, media, annotations and field review. The headless bridge check did not validate physical GPU timing.
- Browser rehearsals covered audio routing and listening recovery, private calls, program and IFB, camera tally, the command center, presenter and media checks, room changes, conditional cues, workstation views and mobile sign-out. The spatial and company workflows exercised save and reload against simulated native data. Audio and video sources were synthetic.

## Before doors

Use [Readiness63.md](Readiness63.md) to repeat the tests on a separate machine. Run an overnight cycle, then test the actual network with 15 physical endpoints, real headsets, program audio and the intended channel mix. Verify live switcher tally, IFB, talkback, backup communication and reconnect behavior. Confirm who controls GO. Check that every desk has the same revision and published media. Rehearse loss of a worker and an endpoint on independent hosts before planning around failover.

The production service, private shows and installed client were left alone. A full-duration rehearsal, multi-host outage and a Windows install, repair, upgrade and uninstall on a disposable account remain outstanding.
