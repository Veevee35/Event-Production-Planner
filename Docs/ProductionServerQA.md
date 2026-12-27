# Production Server verification for 6.4.0

December 27, 2026 · Windows x64 · [Previous report for 6.3.0](https://github.com/Veevee35/Event-Production-Planner/blob/ba025a952187761bcaf8cebc4a85aadf86ccab24/Docs/ProductionServerQA.md)

## What the 15-user test showed

Fifteen simulated users transmitted at the same time while the host saved revisions, accepted field reports and relayed messages. All 22,500 all-call frames reached the other 14 stations once, including users on overlapping channels. The test counted 315,000 deliveries. The 95th percentile for voice relay was 3.3 ms.

These are loopback measurements on one Windows machine. They exclude microphone capture, playout buffers, wireless links and the venue network. They do not establish a maximum crew size, a guaranteed latency or the performance of a particular deployed server.

## Concurrent traffic over TLS

The extracted kit served a temporary 573,201-byte workspace over HTTPS and secure WebSockets. Each run included 60 revisions in about 30 seconds. Times below are 95th percentiles.

| Routing | Audio deliveries | Group text deliveries | Audio | Group text | API |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15 users with overlapping all-call | 315,000 | 3,375 | 3.3 ms | 29.2 ms | 26.5 ms |
| 15 users with seven Whisper pairs | 21,000 | 3,375 | 2.7 ms | 96.6 ms | 36.7 ms |
| 25 users with departments and a director | 180,000 | 9,375 | 12.7 ms | 169.0 ms | 69.4 ms |

Both 15-user runs accepted 100 field reports. The Whisper trial checked recipient isolation, mic state after hang-up and 140 direct messages. Private text p95 reached 133.3 ms. The 25-user run used different routing and 160 reports. Message and API response times rose under that workload.

## Distributed rehearsal and recovery

The 60-second local TLS rehearsal used three independent runner processes with five stations apiece. All three verified delivery and the host matched the final schedule to 183 saves. The run counted 630,000 audio deliveries and 2,745 texts. One station per runner disconnected and rejoined in 15–31 ms. No pacing intervals were missed. A separate 12-second rehearsal verified 40 saves after six concurrent revision retries.

A separate 90-second rehearsal simulated 15 microphone streams with 1% upstream loss. The sender intentionally omitted 639 frames. All 213,979 expected routed deliveries and 1,395 text deliveries arrived, with zero missed scheduling intervals. Voice p95 was 5.4 ms, text p95 was 32.0 ms and API p95 was 19.2 ms. The interrupted station rejoined in 10.6 ms. The test recorded 94 workspace saves and 93 field reports and passed its database check.

## Recovery, devices and packaging

- A worker promotion through a local gateway recovered acknowledged changes in 4.05 seconds. The standby served in 4.38 seconds after a forced worker exit in a separate test. The witness and other services were on this PC. Test independent hosts before relying on failover.
- The release passed 98 Python server tests, 391 JavaScript tests, 62 packaged Development checks and six isolated mail tests. The separate packaged Unreal bridge check covered workstation telemetry, 22 room actors, removal, restore, stale edits, locks, media, markup and crew review.
- Browser checks covered two distinct caller keys, takeover, workstation mismatch, field resolution, all five tour workflows and the five engineering studies. The hardware tests confirmed queued GO and Cut commands were discarded after takeover. Connected checks used simulated switcher responses, a local Companion module host, UDP loopback, timecode test data and two browser players. Browser players are not frame-locked.
- The intercom rehearsal checked role-based Whisper and text, opt-in huddles, three simultaneous synthetic microphones and an isolated observer, director routing, acknowledgments and shift handoff. A separate 15-member private group test checked 210 frame deliveries.
- The Windows package helper restored a practice room and attached assets, then rejected corruption, unsupported entries, traversal and overwrites. The staged installer, Development and Shipping kits matched. All 645 installer files and upgrade metadata for 37 earlier installers were checked.

## Before doors

Use [Reliability64.md](Reliability64.md) to repeat the rehearsal on the show network, with separate PCs and a new trial directory. Run the intended channel mix for the expected show duration. Check acoustics, latency, mic selection, IFB, independent tally and talkback with actual headsets. Check that every desk has the expected booking revision and verified media. Follow [Hardware64.md](Hardware64.md) to rehearse with the actual devices and verify backup playback before arming controls. Check caller handoff and an independent communications path.

No deployed service, installed client or private show was used for the tests. A full-length venue rehearsal, multi-host outage, physical device checks and a real install, upgrade, repair and removal on a disposable account remain unverified.
