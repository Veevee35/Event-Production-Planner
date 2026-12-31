# Event Production Planner 6.10.1 verification

This follows the [6.10.0 audit](PlannerQA-6.10.0.md). The original test failures stay in the suite as regression tests. All examples and rehearsal traffic used synthetic bookings. No customer show or installed Windows copy was used as a test target.

## Changes against the 25 recommendations

| Rank | Change | What the test checks |
| --- | --- | --- |
| 1 | Invalidate queued switcher commands on booking replacement and disarm the desktop. | Delete and restore a booking with the same ID. A previous Cut must never reach the new bridge. |
| 2 | Validate optional show data before replacing the open room. | Current and legacy shows reopen. Ten bad inputs must fail with a diagnostic identifying the field. A rejected replacement preserves the scene. |
| 3 | Carry estimated weight through automatic truck packing. | An estimated speaker cannot become a verified load on a case lid. |
| 4 | Drop released holds when their linked demand disappears. | Reintroducing a kit exposes the shortage. Intentional manual zeroes and spares survive refresh. |
| 5 | Identify simultaneous reservations by booking ID. | Two events with the same title compete for a single processor. |
| 6 | Check department records before restoring a backup. | A valid envelope containing damaged nested data must fail before confirmation or save. |
| 7 | Cancel an on-air cue independently of its timer. | Hold and cancel clear the matching manual or untimed speaker and preserve unrelated state. |
| 8 | Compare retry content for a field receipt. | Identical retries are idempotent. A changed fault report under the same ID returns a conflict. |
| 9 | Include day factors in review validity. | Halving a day changes the budget and reopens the approval. |
| 10 | Apply consistent stock constraints to CSV imports. | Four owned with three reserved and two in service must fail before commit. |
| 11 | Align price rounding between the quote and publication. | A 1.5-hour extension at $99.99 yields $149.99 on both sides. |
| 12 | Keep actual cabinet occupancy in the Operations handoff. | A scan into the missing fourth position of a three-panel wall is refused. |
| 13 | Preserve wireless pack assignments at presenter checkpoints. | A blank on-stage value cannot make a live pack available for reassignment. |
| 14 | Retire rehearsal frames and old publisher leases when a booking changes. | Restoring an ID starts with no stale image. The previous publisher cannot reuse its lease. |
| 15 | Accumulate fractional days at full precision. | A $1,000 day at 33.33% costs $333.30. |
| 16 | Show the active mode, patched span and reason for blocking output. | Compare the native patch, gallery and live audit for every fixture. Check the reason for every preview-only entry. |
| 17 | Build SuperStage 5.8 in an isolated project. | Check engine and module IDs, source freshness and vendor resources at launch. A missing receiver count is identified on 5.8. |
| 18 | Fingerprint release inputs and both Windows archives. | Compare the Development and Shipping runtime files with their build outputs and compare the source manifest with the release commit. |
| 19 | Require the software checks in the release script. | Fail on blocked groups, missing evidence, skipped cases, incomplete suites and regressions. Retain JSON, JUnit and command logs. |
| 20 | Provide a disposable Windows profile rehearsal. | Read-only checks cover MSI identity, costing, shortcut options, the busy-file guard and cabinet contents. Installation, interactive save, repair and removal require a disposable Windows environment. |
| 21 | Promote a standby with 15 connected clients and overlapping private channels. | Verify committed state, reconnect, mute state, private recipients and interruption duration. Headset latency and a full-length mixed-device rehearsal remain field work. |
| 22 | Exercise the control paths with simulated receivers and local loopback. | Check armed state, routing, acknowledgments, loss and recovery. Physical signal, tally, blackout and hot-plug checks require the rig. |
| 23 | Add a paired shared-folder recovery drill. | Two processes exercise merge, conflict preservation and interrupted writes. The adapter models the native writer. A real two-PC SMB interruption remains a separate test. |
| 24 | Export a populated field guide and compare it with the saved booking and calendar. | Compare IDs for events, trips, tasks, cables and units. Decode rendered QR labels, persist offline edits, reimport and test return and reassignment. Verify physical stock separately. |
| 25 | Extend the page inventory with keyboard, scaled-window and persisted-edit checks. | Verify saved records after reopening, reject malformed changes and restore the original snapshot. A page visit alone does not establish editing coverage. |

## Windows test record

The test workstation used UE 5.9 for both native configurations. The build reused existing cooked content and rebuilt the native code, companion tools and Windows packages. A second archive check caught a rebuilt Crew host with a different Python standard-library cache. Shipping uses the exact Crew host tested in Development. The 814 recorded build inputs matched. The local editor startup map differs from the version in Git LFS. The packaged default map is the separate TSAV application map. The local editor map was left untouched.

| Run | Result |
| --- | --- |
| Planner, server, backup and native show recovery | 420, 140, 12 and 12 passed respectively. These include the 19 cases that failed on 6.10.0. |
| Browser and guide | 30 commands passed, including both documentation checks. The 111 destinations rendered 333 times with zero reported issues. The tests exercised 65 Operations editing workflows, nine other session controls and 35 room edits, including all 24 engineering views. |
| Node instrumentation | 47.11% line coverage on loaded planner JavaScript in the Node suite. This number excludes the separate browser, editor and native runs. |
| Native package | 63 scenarios passed. The export check matched all 13 calendar events, two trips and the cable, unit and task IDs in the populated packet. Eight additional integration runs passed against a fresh host or test room. |
| Fixture review | 1,771 definitions, 5,395 visible parts and 28 sheets. 1,670 lights passed encoding. Of the 36 preview-only profiles, 16 have footprint mismatches, 12 have overlaps, seven have unsupported mappings and one has an invalid source. Another 65 entries are non-light items. Output eligibility did not change. |
| Mobile | Seven automated checks passed using simulated installation and protocol, mixer, phone control and video tests. |
| Editors | Both editor builds and compatibility checks passed. All ten 5.9 lighting and scene tests passed with an in-memory cache. The 5.8 editor exited before a report, including with the vendor plugin disabled. SuperStage runtime behavior remains unverified. |
| Standby and field simulations | 100 direct standby requests returned the intended 503 response. All three software field trials passed. The gateway recovered in 4.125 seconds in the 15-user TLS drill. Three timeouts, one TLS EOF and two aborted probes occurred during the outage. After reconnection, seven pairs delivered 336 private audio frames and 14 private texts to the intended recipients. |

During simultaneous Unreal builds a process test timed out in the pairing command, before either worker started. The full rerun passed. The suite now allows 30 seconds for initial provisioning only. Recovery deadlines stayed unchanged. The final server test measured 4.08 seconds for promotion and 4.36 seconds for recovery following abrupt process loss.

## Release verification

Both Windows archives matched the 814 source inputs. All 702 embedded files passed verification. Windows Installer metadata was checked against 44 prior installer packages, including 6.9.0 and 6.10.0. The independent installer pass matched 119 planner and fixture files and 85 server entries. The six helper and installer checks passed. These were non-installing checks. The [release notes](../Releases/v6.10.1.md) include the SHA-256 checksum.

The [illustrated pre-show checklist](https://veevee35.github.io/Event-Production-Planner/pre-show.html) adds a separate web-only test for navigation, mobile layouts, completion, reset and print. The updated guide has 204 HTML pages, 199 lessons and 1,083 steps.

### Repeated TLS load tests

Each scenario ran for 60 half-second rounds on loopback. All five completed with the expected recipients, a total of 1,408,500 audio deliveries. The 95th percentile reports server relay and request times in milliseconds. Physical headset latency remains unmeasured.

| Users and routing | Audio deliveries | Audio p95 | Text p95 | API p95 |
| --- | ---: | ---: | ---: | ---: |
| 15 all-call | 315,000 | 3.8 | 110.2 | 52.6 |
| 15 split | 217,500 | 3.1 | 94.8 | 43.4 |
| 15 seven Whisper pairs | 21,000 | 2.3 | 29.7 | 22.5 |
| 25 department groups | 180,000 | 8.9 | 39.9 | 35.5 |
| 50 department groups | 675,000 | 43.6 | 80.4 | 85.3 |

In an earlier run with concurrent native and browser work, 50-user text delivery reached 2,240.9 ms at the 95th percentile. The repeat measured 80.4 ms. Run a full-show rehearsal on the intended hardware before relying on the higher client counts. The department trials do not establish 50-way all-call capacity.

## Reproduction

See the [suite instructions](../Build/QA/README.md), [equipment and shared-folder trials](../Build/QA/FieldTrials.md) and [Windows release checklist](WindowsRelease.md). Checks that require a person or additional equipment are intentionally separate from the software results.
