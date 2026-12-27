# Production server rehearsal for 6.0.2

The target was 15 active users. These tests used synthetic bookings and individual keys on one Windows workstation. They exercised the server from the packaged ZIP against a temporary SQLite database. No live server or customer data was used.

## Mixed traffic over TLS

Five planners, five technicians and five warehouse accounts joined the same Production channel. One sent synthetic 20 ms voice frames for three minutes while the other 14 listened. All 15 sent chat. One planner edited the same 573,201-byte workspace twice per second while the other desks polled or checked the inbox. Field users refreshed their guides, submitted reports and repeated some submissions with the same receipt ID. Unreal package tests were running concurrently.

| Measurement | Observations | Median | 95th percentile | 99th percentile | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Server request and response | 5,460 | 26.2 ms | 66.7 ms | 125.2 ms | 532 ms |
| Chat delivery, including persistence | 20,250 | 57 ms | 169.7 ms | 332.2 ms | 679 ms |
| Voice frame relay | 126,000 | 1.1 ms | 3.2 ms | 6.2 ms | 34.8 ms |

All 1,350 messages arrived in order at all 15 clients. Each listener received all 9,000 voice frames in order. The test verified the final revision after 360 updates, the last cue text, 600 distinct reports, 600 inbox summaries and SQLite integrity. The voice measurement runs from socket send to socket receive. It excludes input, buffering, speakers and real network delay.

In an earlier run a busy listener lost frames while a text write waited on SQLite. The server now queues text writes separately from socket processing. A regression test blocks a message write until the same listener receives audio. A slow network can still lose late frames. The server discards audio queued over 250 ms.

## Concurrent editors and recovery

A separate run drove 15 actual desktop forms in simulated browser windows on one Node thread against a real HTTP server. All submitted independent edits to the same starting revision. The final run saved all 15 in 6.69 seconds under concurrent load, with 50 stale attempts merged. All desks converged. The average upload was 1,465 bytes per save attempt for a 190,356-byte workspace. This measures a simultaneous burst and includes the cost of rendering all 15 forms on one thread. The normal background check runs every two seconds while idle.

Additional checks covered competing edits to one field, last-unit stock contention, a lost save response, replacement keys, malformed edits, long replay chains, full-copy fallback, upgrade of an older database, backup and recovery, access roles, guide withdrawal, offline resubmission, field photos, client approvals and stale proposals. Browser checks used synthetic microphone input and a simulated native Windows capture source. They covered decoded playback, text, channel switching, reconnect, push-to-talk release, duplicate sessions, revocation and sign-out.

## Repeating the rehearsal

Follow the [server setup and test instructions](../Build/ShowServer/README.md). Set PLANNER_ROUNDS to 360 for this workload. Use a test certificate trusted by the test clients. To test extracted files, set PLANNER_TEST_KIT to the folder containing the extracted server.py.

Before using this for cues, repeat the checks on the intended network with the actual devices and headsets. Test Wi-Fi roaming, audio handoff, a server restart and the largest expected booking data. Use a backup communication path during a show. A three-minute loopback run cannot establish all-day performance, WAN behavior or performance near the 96 MB document limit.
