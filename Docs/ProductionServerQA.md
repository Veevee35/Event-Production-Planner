# Whisper mode and production server rehearsal for 6.0.4

Fifteen simulated crew members used the production server on one Windows workstation. Five planners, five technicians and five warehouse staff used separate access keys on a test booking. The tests used TLS on loopback, a disposable SQLite database and a 573,201-byte workspace. Each microphone sent a numbered 20 ms frame 50 times a second. Each listener had to receive exactly the expected speakers and frames in order.

## Seven simultaneous Whisper calls

Seven pairs spoke in both directions for three minutes. The fifteenth person transmitted and listened on three overlapping group channels. No private audio or direct text reached the wrong listener. No group audio reached either participant in any call. The test checked that ending a call left microphones off. All 15 people sent group texts while the desks saved 360 revisions and field staff submitted 600 distinct reports. The test checked the final revision, cue, report and summary counts and SQLite integrity.

| Measurement | Count | Median | 95th percentile | 99th percentile | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Whisper audio frames received | 126,000 | 1.4 ms | 4.0 ms | 7.0 ms | 22.0 ms |
| Direct messages received | 840 | 56.6 ms | 77.1 ms | 87.3 ms | 101.1 ms |
| Group text deliveries | 20,250 | 47.8 ms | 67.6 ms | 79.3 ms | 97.2 ms |
| Server requests | 5,460 | 21.4 ms | 46.1 ms | 59.9 ms | 88.3 ms |

Direct message timing excludes sender acknowledgments. The test separately checked one acknowledgment per message. The three Python server modules matched the final package byte for byte. A second 24-second run from the final ZIP delivered all 16,800 private frames and 112 direct messages. The 95th percentile was 3.9 ms for audio relay and 76.9 ms for direct messages.

## Group voice and synchronization

Two 48-second runs with 15 users each included 96 saves, 160 unique field reports and 5,400 group text deliveries. With all users talking and listening on three shared channels, 504,000 frames arrived once each. With the director on all channels and other operators talking to one department and listening to two, all 348,000 expected frames arrived. The 95th percentile for voice relay was 5.2 ms and 4.2 ms respectively.

To check how additional users affect performance, we ran the same all-channel workload from the final ZIP for 18 seconds at each crew size. The table shows deliveries and 95th percentile times. Other package checks ran on the workstation during these tests.

| Active users | Voice deliveries | Voice relay | Group text | Server request |
| ---: | ---: | ---: | ---: | ---: |
| 3 | 5,400 | 0.8 ms | 26.1 ms | 26.8 ms |
| 6 | 27,000 | 1.5 ms | 68.3 ms | 37.2 ms |
| 9 | 64,800 | 2.2 ms | 98.8 ms | 50.0 ms |
| 12 | 118,800 | 2.3 ms | 103.9 ms | 59.9 ms |
| 15 | 189,000 | 4.5 ms | 286.6 ms | 81.7 ms |

Group chat latency varied. In the short run at 15 users the slowest message took 793 ms. A 90-second repeat at 15 users delivered all 945,000 voice frames and 10,125 group texts. It covered another 180 saves and 300 reports. The 95th percentile was 4.4 ms for voice, 125 ms for group text and 65.5 ms for server requests. The slowest group message took 194.4 ms in this repeat. The results show occasional delays, even on a local host. Use voice for time-sensitive cues and rehearse under the expected disk and network load.

In a separate simultaneous edit test, 15 simulated desks saved independent changes to a 190,356-byte document from the same starting revision. All edits converged in 4.03 seconds with 49 stale attempts merged. Requests averaged 1,464 bytes per save attempt. Recovery checks covered a lost acknowledgment, a true conflict preserving the losing copy and a revoked key.

## Access, recovery and microphone checks

Chromium tests used synthetic microphones on desktop and phone layouts and a simulated Windows capture bridge. They covered independent Talk and Listen routing, all-call, offline and live direct texts, unread counts, separate drafts, crossed calls, accept, decline, simultaneous speech, mute, minimized controls, hangup, hidden pages, reconnection and access withdrawal. Server tests covered expiry, duplicate sessions, assignment changes, offline contact updates, identical display names, retry handling, the 100-message retention limit, backup and recovery. A test of a third participant on the same channels checked isolation from both private media and text.

## Repeat and interpret the test

Follow the [server test instructions](../Build/ShowServer/README.md) with a disposable database and a trusted test certificate. Set PLANNER_TEST_KIT to the extracted server directory. Set PLANNER_MATRIX to whisper and PLANNER_ROUNDS to 360 for the private calls. Use all or split with 96 rounds for group routing. For the crew size comparison, use all with 36 rounds and PLANNER_USERS set to 3, 6, 9, 12 and 15 in turn.

The timings measure socket traffic on one computer. They exclude headset capture, playback buffering, Wi-Fi and venue network latency. Rehearse with actual devices, the largest expected booking, network interruptions and a server restart. With 15 open group mics and all users listening, allow about 54 Mb/s outbound for audio alone before overhead. A host drops stale voice frames to keep old cues from queuing. Leave headroom for uploads and keep a backup communications path available.

[Previous 6.0.3 group intercom rehearsal](https://github.com/Veevee35/Event-Production-Planner/blob/8bc9923680a8b9a1b244cce19858021e2c9a72d0/Docs/ProductionServerQA.md)
