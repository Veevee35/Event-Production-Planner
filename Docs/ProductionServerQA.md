# Production server rehearsal for Event Production Planner 6.2.0

The 15-person target passed a short test on one Windows workstation. The busiest 15-person run used a microphone stream at every station. The real venue, wireless network, headset hardware and an entire production day still need a dress rehearsal.

## Encrypted traffic from the release kit

Each run used the extracted PlannerServer.zip, TLS over loopback, a disposable database and 60 workspace revisions while stations sent numbered audio frames, texts and field reports. Each microphone generated 50 frames per second for approximately 30 seconds. Times are 95th percentiles. Voice measures server relay and local transport. It excludes sound capture, audio encoding, speaker buffers and venue network distance.

| Stations and routing | Delivered voice frames | Group text deliveries | Voice relay | Group text | API request |
| --- | ---: | ---: | ---: | ---: | ---: |
| 15 · Three overlapping all-call channels | 315,000 | 3,375 | 2.9 ms | 29.3 ms | 24.4 ms |
| 15 · Seven simultaneous private pairs | 21,000 | 3,375 | 2.1 ms | 85.0 ms | 31.6 ms |
| 25 · Department routing and director | 180,000 | 9,375 | 11.0 ms | 128.3 ms | 63.7 ms |

The all-call test sent 22,500 frames on three overlapping channels. Each of the 14 other stations received each frame once. The Whisper test used seven full-duplex pairs plus an unpaired station. It checked recipient identity, the microphone state after hang-up and 140 direct messages with a 95th percentile of 101.2 ms. The 25-station run used six departments with an all-call director. The different recipient counts affect latency. This is not a 25-person all-call rating.

## Interruption and recovery

- The isolated rehearsal tool ran 15 stations with 15 active microphone streams for 10 seconds on loopback HTTP. The generator omitted 224 frames at source with the 3% loss setting and interrupted two station connections. Both reconnected. All 23,413 expected voice deliveries and 195 group text deliveries arrived. Voice relay was 6.7 ms at the 95th percentile.
- A separate eight-second scale check used 100 stations, three active microphones, 1% simulated loss and one interrupted station. It delivered all 52,303 expected voice frames and 1,000 group texts. Voice relay was 68 ms at the 95th percentile. This test does not establish capacity with 100 simultaneous microphones.
- The loss setting skips selected frames before transmission. It does not mimic a congested network or retransmissions. Expected counts exclude those omissions. Both tests verified database writes.
- With a gateway and two workers on one machine, terminating the active worker let the standby serve through the gateway in 4.36 seconds. The controlled promotion test recovered acknowledged writes. Keep the gateway and authoritative database available. Intercom users must rejoin after a service interruption.

## Operator and design checks

- The Windows Development package passed 62 checks across four suites. Automated tests also passed for the planner and microphone controls (346), server (67) and local mail helper (6). The final server kit matched the Development, Shipping and installer payload copies byte for byte.
- The packaged native app and Chromium exercised a saved room with 22 supported objects, removal and restoration, a stale change, lock enforcement, media verification, a field review pin and return scheduling. The check used a temporary project, an isolated server and synthetic Operations data.
- Additional browser checks covered calling cues and acknowledgments, presenter displays, review playback, mixer recalls, call lights, input and output selection, bridge isolation and device loss. Audio and USB tests used synthetic devices. Planning checks used a 72-cabinet wall with a 2304 × 1152 test raster, patch exchange, network samples and saving a purchase scenario without changing stock.
- Changes to supported equipment, lighting programs and cable plans are reviewed before applying. Live moves use object claims. Use matching room files for cameras, imported geometry and other local changes. Confirm file references on every machine. Show Lock protects attached desks that have received the lock.

## Before the first show

Read the [server test instructions](../Build/ShowServer/README.md) and [rehearsal guide](Caller62.md). Repeat the test on a disposable booking with separate user accounts on the actual venue network. Verify full-duplex intelligibility, Whisper and direct-text privacy, time-critical cue replies, edits to the same and different objects, failover and headset reconnection. Watch the audio drop counters throughout a full shift. Keep independent backup communications available.

Outstanding field checks include multiple physical hosts, real control surfaces, headsets, bridge hardware, switch telemetry and external consoles. A live Windows upgrade, repair and uninstall on a disposable account remain separate from the package checks. No live event data was used.

[Design and strike](Design62.md) · [Intercom controls](Intercom62.md) · [Show calling](Caller62.md) · [A/V studies](AV62.md) · [Purchasing](Purchasing62.md) · [Gateway setup](Resilience.md) · [Previous rehearsal](https://github.com/Veevee35/Event-Production-Planner/blob/fd2f10ac7da52ca21d6c6ce8496f10e1388b9d31/Docs/ProductionServerQA.md)
