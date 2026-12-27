# Full-duplex intercom and production server rehearsal for 6.0.3

Fifteen simulated users on a Windows workstation sent and received audio simultaneously while editing bookings, exchanging chat and submitting field reports. Each test ran over TLS on loopback with individual keys, a disposable SQLite database and a 573,201-byte workspace. Five planners, five technicians and five warehouse users joined one booking. No customer data or live server was involved.

## All microphones open for three minutes

Everyone transmitted and listened on the same three channels. Each sender generated 9,000 numbered 20 ms frames. Each listener had to receive every frame from the other 14 speakers once in order, with no local sidetone and no duplicates from shared channels. Every expected delivery passed. All 15 users also sent text messages to Production. The test verified the final cue and revision after 360 saves, 600 distinct reports and inbox summaries, and SQLite integrity.

| Measurement | Deliveries or requests | Median | 95th percentile | 99th percentile | Maximum |
| --- | ---: | ---: | ---: | ---: | ---: |
| Server request and response | 5,460 | 27.6 ms | 68.5 ms | 123 ms | 350.5 ms |
| Chat delivery including persistence | 20,250 | 59.4 ms | 158.2 ms | 287.6 ms | 391.5 ms |
| Voice frame relay | 1,890,000 | 2.7 ms | 6.6 ms | 14.3 ms | 40 ms |

The relay measurement covers socket send through socket receive on the test machine. It excludes microphone capture, playback buffering, speakers and venue network delay. Unreal package checks ran concurrently. The three Python server modules in this rehearsal matched the final kit byte for byte. A separate 18-second check using the final ZIP delivered all 189,000 expected frames, with a 4.2 ms 95th percentile.

## Director and split departments for one minute

The director transmitted and monitored three channels. Each other participant sent to one channel and monitored two. The test computed the expected speaker list for each recipient separately. All 435,000 expected voice deliveries arrived, with no gaps, duplicates or unexpected recipients. The 95th percentile was 4.6 ms for relay, 144.4 ms for chat and 74.8 ms for requests. This run used the final ZIP and also verified 120 saved revisions, 200 distinct reports and 6,750 chat deliveries.

An initial test changed every listener to all channels when stopping transmission, allowing the last frames from other departments to reach those new listeners. The corrected test leaves each listening selection unchanged when closing the mic. It still rejects any unexpected, repeated or out-of-order frame.

## Mixer, assignments and recovery

Chromium checks used synthetic microphones with three simultaneous callers on the actual field interface and a simulated Windows input on the Operations desk. They exercised two independent departments, an operator monitoring and talking to both, all-call, listen-only and send-only states, switching text during speech, collapsing an open mic, immediate mute, hidden pages, reconnect and sign-out. Mixer checks included 14 simultaneous incoming streams and local capture. Separate tests covered custom names, live reassignment, empty assignments, stale manager changes, deletion, name reuse, key revocation, database migration and backup recovery.

In a separate run 15 simulated desktop forms on a single Node thread saved independent edits from the same starting revision in 5.20 seconds. All desks converged after 57 stale attempts were merged. Average upload size was 1,465 bytes per attempt for a 190,356-byte workspace. The test also verified lost acknowledgments, true conflicts and recovery after replacing an expired or revoked key.

## Repeat the test

Follow the [server setup and test instructions](../Build/ShowServer/README.md). Set PLANNER_ROUNDS to 360 for the three-minute run. For the split test use PLANNER_MATRIX=split and PLANNER_ROUNDS=120. Set PLANNER_TEST_KIT to the extracted kit directory and use a test certificate trusted by the clients.

Before relying on the intercom for cues, rehearse with actual headsets on the intended network. Include Wi-Fi roaming, a server restart and the largest expected bookings. Fifteen continuously open microphones with all users listening to everyone require approximately 54 Mb/s outbound for audio on the server before transport overhead. Leave headroom for other traffic. The server drops audio delayed more than 250 ms to avoid playing old cues. A loopback test cannot establish all-day performance or end-to-end latency at a venue. Keep a backup communications path available.
