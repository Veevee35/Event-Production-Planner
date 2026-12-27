# Production server verification for 6.5.0

December 27, 2026 on Windows x64. See the [previous report for 6.4.0](https://github.com/Veevee35/Event-Production-Planner/blob/5ab6fd3bc7fadfbc681c84504af9077df6c02b99/Docs/ProductionServerQA.md) for the earlier distributed rehearsal.

## Findings for a 15-person crew

The new kit served 15 simultaneous synthetic talkers on one Windows workstation over TLS. Overlapping all-call subscriptions delivered all 315,000 expected audio frames once. Two 30-second runs with seven Whisper pairs also passed every routing and sequence check. A separate Whisper run stopped on a sequence gap. Rehearse on the venue network with real headsets before using this for a show.

| Workload | Audio deliveries | Channel text deliveries | Voice relay p95 | Channel text p95 | API p95 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15 users, overlapping all-call | 315,000 | 3,375 | 4.6 ms | 63.0 ms | 31.8 ms |
| 15 users, seven Whisper pairs, first repeat | 21,000 | 3,375 | 3.2 ms | 132.8 ms | 51.8 ms |
| 15 users, seven Whisper pairs, second repeat | 21,000 | 3,375 | 2.7 ms | 106.5 ms | 38.1 ms |
| 25 users, director and departments | 180,000 | 9,375 | 12.1 ms | 155.1 ms | 67.5 ms |
| 15 users, seven Whisper pairs, 90 seconds | 63,000 | 10,125 | 2.1 ms | 89.0 ms | 32.1 ms |

Each 30-second run exercised 60 booking revisions on a 573,201-byte workspace. The completed runs checked the final saved edit, unique text messages in identical order, exact recipient counts and frame sequences, and the field inbox. The 15-user runs accepted 100 reports each and the 25-user run accepted 160. Each 30-second Whisper repeat also checked 140 direct messages, isolation of the unpaired user and microphone state on hang-up. Private text p95 was 141.1 ms and 109.5 ms respectively.

**Observed gap.** During the first Whisper trial the receiver at index 11 received frame 1200 from sender 10 when it expected 1199. That is a missing 20 ms frame at the point where the assertion stopped the run. Other local rendering tests were running at the time. The log does not establish the cause or a total drop rate. The repeats retained the original strict checks. After the rendered package checks finished, a longer run passed 90 seconds with 180 booking edits, 300 reports, 420 direct messages and all 63,000 expected private voice deliveries. Private text p95 was 96.1 ms.

The figures measure relay and request time on loopback. Device capture, physical network travel, local playback buffering and headset latency are outside these numbers. The different routing patterns also change delivery counts. Neither group size establishes a hardware or network capacity limit.

## Additional checks

- The network qualification exercise returned all 300 HTTP round trips from 15 authenticated stations on the same computer. HTTP retries can mask transport loss. Use the optional UDP probe in [Comms65.md](Comms65.md) for a separate datagram check.
- The server suite passed 104 tests. A snapshot test now waits for the separate incident record before comparing worker revisions. Recovery through the stable gateway took 4.08 seconds in one promotion test and 4.38 seconds after killing an isolated worker. A separate gateway reconnect check verified that talking requires rearming the microphone.
- The planner and audio checks passed 418 JavaScript tests. Browser exercises covered cross-window search, guided help, booking and production book output, graphics and shot rehearsal, and live crew workflows. The broadcast UI used simulated native responses. Native device routing remains unverified.
- The Windows development package passed 62 checks. A separate rendered room test placed a calibrated reference, traced walls and an arch, scheduled audience reactions, captured a review option, exported a JPEG and a silent AVI, then saved and reopened the project. The saved plan contained four reactions, two queued jobs, a lighting look and the presentation option. Each of the twelve frames had a valid index entry and JPEG boundaries. This test used a preselected drawing. The Windows helper separately converted PDF page one and a PNG and rejected the missing second page. The event builder preview left the existing room unchanged.

## Before doors

1. Update the server and every station together. Keep a backup of projects and the server database. Follow [Comms65.md](Comms65.md) to qualify each station, try the intended audio processing and check gateway recovery with talk closed.
2. Repeat the mix in [Reliability64.md](Reliability64.md) on separate computers over the intended network for the duration of the show. Monitor the incident recorder, revision status, gaps, late packets, queue pressure and audible dropouts while rendering and syncing media. Retain the report before restarting services.
3. Rehearse all-call, simultaneous talk and listen, private calls, direct text and director handoff with real headsets. Keep independent backup communications. Confirm NDI input, video output and external devices on site before relying on them.

No service was deployed and no existing Windows installation or customer show was changed. A full-length multi-host rehearsal, real encoder and device checks, and installation, in-place upgrade, repair and removal on a disposable account remain outstanding.
