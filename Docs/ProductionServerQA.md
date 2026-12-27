# Production server rehearsal for Event Production Planner 6.1.0

The 15-user rehearsal passed on a single Windows workstation. All expected voice and group text deliveries arrived while planners saved revisions and field users sent reports. This is a short test with generated traffic. A venue network, real headsets and the show computers still need a dress rehearsal.

## Load and delivery

Each row covers about 30 seconds of TLS traffic on loopback with a fresh test database, a 573,201-byte workspace and 50 microphone frames per second from each person. The timings below are 95th percentiles. Voice measures the relay of a numbered audio packet, excluding capture, encoding, playback buffers, headset latency and venue network travel.

| Active people | Routing | Voice deliveries | Text deliveries | Voice relay | Group text | API request |
| ---: | --- | ---: | ---: | ---: | ---: | ---: |
| 15 | Everyone on three overlapping channels | 315,000 | 3,375 | 5.6 ms | 32.6 ms | 31.8 ms |
| 25 | Six departments with an all-call director | 180,000 | 9,375 | 10.3 ms | 127.9 ms | 51.0 ms |
| 50 | Six departments with an all-call director | 675,000 | 37,500 | 50.5 ms | 326.7 ms | 131.0 ms |

Each run completed 60 revisions. The server accepted 100 field reports at 15 users, 160 at 25 users and 330 at 50 users. At 15 users, each of the 22,500 frames reached the other 14 listeners exactly once even though the channels overlapped. The larger runs routed audio by department, reducing the number of listeners per speaker. At 50 users, the slowest group text took 691 ms. Use these results for capacity planning only. They do not establish a 50-person all-call rating.

## Voice and private conversations

- Seven pairs held simultaneous full-duplex Whisper calls during a separate 15-user run against the extracted release kit. The test checked recipient identity, microphone state after hang-up, and delivery of all 21,000 private audio frames and 140 direct texts. The 95th percentiles were 3.0 ms for audio relay and 32.7 ms for direct text.
- A separate browser rehearsal used 15 Chromium pages with synthetic microphone input, ten using Opus and five using PCM. The test counted 65,450 audio deliveries and checked playback and self-echo. Browser and mixer tests covered routing and reduced-level group monitoring during a private call.
- A desk and a phone-sized browser shared a live booking. The test exercised the countdown, standby, acknowledgment, an incident linked to a field item, assignment, resolution and a role change. It also saved data in all five new Operations tools. Browser tests use a substitute for the Windows host bridge.

## Synchronization and recovery

- Fifteen simulated desks finished concurrent edits in about 4.5 seconds, merging 52 stale save attempts. The tests also exercised recovery of encrypted drafts and conflict handling. An offline Operations desk requires a prior successful sign-in. Live speech and cues are never replayed on reconnection.
- With an active worker, standby and gateway on the same machine, terminating the active process allowed the standby to serve through the gateway in 4.34 seconds. The test recovered acknowledged writes. The gateway and its authoritative database must remain available. Intercom users must rejoin after interruption.
- The packaged Development app accepted a shared object move and rotation, rejected stale changes and an invalid session, and restored the original placement. A separate rehearsal recalled a design with 22 objects and exercised undo, redo and reopening. Shared layout requires matching copies of a saved room. It synchronizes position and rotation of existing eligible objects. Exchange updated files separately for changes to the object list, media or programming.

## Release checks and field validation

The Windows suites passed 62 packaged checks. The automated checks included 325 planner and microphone tests, 50 Python server tests and six isolated mail helper tests. The final server archive matched the Development, Shipping and staged installer copies byte for byte.

To repeat the isolated load test, follow the [server test instructions](../Build/ShowServer/README.md) and run `node Build/ShowServer/test_scale.cjs` with a temporary TLS certificate and key. For the venue rehearsal, use a disposable booking and real accounts on the intended network. Confirm that cue replies arrive, voice is understandable in both directions, no private text or speech crosses to another operator, and the dashboard shows no accumulating audio drops. Check separate edits, same-field conflicts, loss of one worker and reconnecting headsets. Maintain independent backup communications during the rehearsal.

A multi-host failover test, a full-shift soak, a hands-on check of the native beltpack with physical headsets and a live Windows upgrade, repair and uninstall remain outstanding. No live event data was used.

[Intercom guide](Intercom.md) · [Recovery and gateway setup](Resilience.md) · [Engineering tools](EngineeringTools.md) · [Previous rehearsal](https://github.com/Veevee35/Event-Production-Planner/blob/d51c65383153aa9650f8a9cc0360ef8fc6c34523/Docs/ProductionServerQA.md)
