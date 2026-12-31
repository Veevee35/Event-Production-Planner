# Event Production Planner 6.10.0 | QA findings and 25 priorities

**Windows · 31 December 2026 · Hold live-show sign-off**

A simulated Cut survived deletion and immediate restoration of its booking. The native loader also opened and played four damaged show files. Truck Pack treated an estimated weight as measured. These three failures justify holding sign-off even though all 63 normal packaged desktop scenarios passed.

**For an upcoming show**, keep switcher writes disabled when restoring or replacing a booking. Start a fresh rehearsal session, confirm Program and Preview and check that the command queue is empty before arming. Preserve a separate known-good project before opening or importing a suspect copy. Check equipment availability, case weights and approved prices against the source records.

This audit added regression tests and repaired test fixtures. The 6.10.0 application and MSI are unchanged. The failed expectations below are active and return a failing exit code. The [suite instructions](../Build/QA/README.md) cover reruns and field verification.

## What passed and what failed

| Test population | Passed | Failed | Scope |
| --- | ---: | ---: | --- |
| Planner | 414 | 6 | 405 existing cases and 15 new ones |
| Production server | 127 | 8 | 113 existing cases and 22 new ones |
| Browser backup and restore | 8 | 1 | Real import, export and confirmation controls with a simulated file host |
| Native file recovery | 4 | 4 | Real Development executable, eight disposable practice files |
| **Total for these four suites** | **553** | **19** | **572 cases, including 54 new cases** |

All 518 pre-existing planner and server cases passed. The 19 failed cases fall into 15 issues. Four damaged-file cases share one loader defect, and two cue cases share one cancellation defect. The following checks use different units, so they are reported separately.

| Additional checks | Result | What the evidence covers |
| --- | --- | --- |
| Windows Development package | 63/63 scenarios | Phase2 1, Production 31, Events 29, Fixtures 2. The separate 17-case headless run overlaps these. |
| Native bridge and hosted crew | 8/8 workflows | Real room save and recall, alternate designs, concurrent placement, speaker geometry, 100 LED configurations, studio render/export, project lock, QR decode, restart and reissue |
| Desktop, browser and server workflows | 26/26 scripts | Includes six formerly manual HTML pages, full browser sessions, 15 editing desks, telephone and desktop comms, Companion module startup, OSC loopback and simulated switcher |
| Route inventory within that run | 222/222 visits | 74 Operations destinations including Crew and Join, 13 planner tabs and 24 engineering tools. Each opened in a populated 1536 × 960 workspace and an empty 800 × 640 workspace. |
| Android Crew | 7/7 checks | Installer guardrails, two Java sessions, audio compilation and 15-stream mixer, phone UI, video tests and viewer. No physical device was used. |
| Lighting library | 1,771 definitions, 5,395 visible parts, 28 sheets | Gallery checked against runtime data. One flagged source and 36 preview-only modes still require review. |
| Windows helpers | Passed | Six mail tests with local SMTP, transfer archive integrity and rejection cases, OBJ, STL, GLB, glTF, SKP, PLY, Blender, FBX, USD and Alembic conversions |
| Installer | Passed static and controlled checks | 702 payload files, 119 planner/fixture inputs, 85 server archive entries, two practice shows, shortcuts, busy-app protection, checksum and 6.9.0 upgrade metadata. No installation was performed. |
| Tutorial | 2/2 build checks plus browser workflow | 199 lessons, 1,083 steps, 43,770 relative links and simulated release/download states on 203 pages |
| Editor and SuperStage | **Blocked** | 320 source files newer than local editor DLLs. Timestamps are a warning. The UE 5.8 SuperStage engine and project modules have different build IDs. |

The Node unit run reported 47.06% line coverage across the 56 planner JavaScript files it loaded. This figure excludes Chromium and native execution and excludes modules the Node run never loaded. A successful route visit proves navigation and rendering. It does not exercise every edit, combination of settings or device.

## Ranked changes

The order reflects the consequence of an incorrect result during a show, the risk of losing work, and whether an operator can detect the problem before relying on it. Priorities 1–15 are reproduced failures. Each row includes a condition for closing the issue.

### First fixes for show control and saved work

| # | Change | Reproduction and acceptance condition | Start in |
| ---: | --- | --- | --- |
| 1 | **Discard old switcher commands when a booking ends.** | Queue Cut, delete the booking and restore its ID 500 ms later. The next simulated bridge pulse received Cut. Invalidate queued commands and leases after a successful deletion and require a new arm before accepting writes. | `ShowServer/server.py`, `hardware64.py` |
| 2 | **Validate a whole show before replacing the open scene.** | Truncated plan JSON, a numeric plan, truncated event setup and an array in settings all opened and played. Validate present fields before replacing actors or clearing recovery data. Reject bad files with field-specific errors, preserve the active room and continue to open valid legacy files. | `TSAVProjectSubsystem.cpp`, `TSAVPlanningSubsystem.cpp` |
| 3 | **Keep estimated weights out of automatic stacking decisions.** | A 20 kg estimated speaker in a 10 kg case was accepted on a lid with no weighing flag. Normalize the native `estimated` and truck `massEstimated` fields. Flag the case until a measured gross is entered. | `ShowPlanner/truck.js`, `inventory.js` |
| 4 | **Retire released holds when a linked pull disappears.** | Release one kit, remove it from the room and bring back four with one owned. The prior release suppressed the three-unit shortage. Preserve intentional manual overrides and require a fresh hold for a new pull. | `desk.js`, `logistics.js`, `booking.js` |
| 5 | **Count overlapping bookings by stable ID.** | Two bookings named alike needed two LED processors with one owned. The live room summary showed no conflict. Show the one-unit shortage with distinct booking identifiers. | `live-ui.js` → `roomReview` |
| 6 | **Reject damaged department data before importing a plan.** | A valid backup envelope with a malformed seating register triggered a save, then Floor Plan reported an invalid register. Run department validators before replacing state. On failure, retain the prior inventory and seats and issue no write. | `app.js` restore handler, `floor.js` |
| 7 | **Clear the cancelled cue independently of its timer.** | Go → Hold → Cancel left the same speaker on stage for untimed and manually timed cues. Clear matching on-air state on all desks. Preserve unrelated manual clocks and any different cue already on stage. | `ShowServer/live.py` |
| 8 | **Detect conflicting field-report retries.** | A repeated receipt ID with a new fault note got HTTP 200, but only the initial note remained. Keep identical retries idempotent, return a conflict for changed content and leave the unsent report available. | `ShowServer/server.py` reply handling |

### Next fixes for planning, billing and crew

| # | Change | Reproduction and acceptance condition | Start in |
| ---: | --- | --- | --- |
| 9 | **Reopen cost approvals after day-factor changes.** | Changing a day from 100% to 50% changed a $1,000 total to $500 while review stayed current. Include the factors in the budget signature and mark pricing, approval, invoicing and actuals for review. | `impact.js` |
| 10 | **Use the same stock checks for room and warehouse CSVs.** | A room import accepted four owned with three reserved and two in service. The warehouse rejected it. Validate the merged record before committing any rows and identify the bad row. | `inventory.js`, `booking.js` |
| 11 | **Use one currency rounding rule for quoting and publication.** | The desktop accepted 1.5 hours × $99.99 as $149.98. The server expected $149.99 and returned HTTP 422. Use the same decimal line-extension and tie rule in both implementations and verify the published packet. | `business.js`, `ShowServer/server.py` |
| 12 | **Carry actual LED cabinet positions into Operations.** | A three-panel 2 × 2 design omitted R2 C2. A cabinet still scanned into that hole. Persist the occupied grid, reject the scan before modifying asset history and retain legacy rectangular walls. | `operations.js`, `production-tools.js` |
| 13 | **Keep wireless packs assigned through presenter checkpoints.** | A blank mic at On stage released RF 02 for a second presenter. Preserve the active pack or reject the blank until return or an explicit reassignment. | `ShowServer/live.py` presenter visit |
| 14 | **Clear rehearsal frames and publisher leases on booking replacement.** | After deletion and restoration with the same ID, the previous image was still live at 500 ms. Require a fresh publisher, reject its predecessor and show an offline slate until a fresh frame arrives. | `ShowServer/rehearsal69.py`, `server.py` |
| 15 | **Keep full precision when accumulating billable days.** | A $1,000 day charged at 33.33% produced $330.00. Sum the unrounded factors and round the final currency extension to $333.30. | `logistics.js` → `rateRows` |

### Reliability and remaining test gaps

These ten changes address configuration findings, verification gaps and deployment risk. They are separate from the 19 failed cases.

| # | Change | Evidence and definition of done |
| ---: | --- | --- |
| 16 | **Reconcile fixture footprints and preview-only warnings.** | Review the 36 preview-only modes and the flagged source. For the 16 footprint warnings, compare catalog, active mode and patched spans. Display the actual start, end, universe and reason for refusal. Exercise corrected modes on a receiver. |
| 17 | **Separate the UE 5.8 and 5.9 editor builds.** | The 5.8 engine reports build 55116800 while project modules report 61469031. Verify all module build IDs before launch, keep separate output directories and run an editor map smoke test on each compatible build. |
| 18 | **Make builds traceable to the tested source.** | GitHub and GitHub Desktop were at `b200f95e`, while the development directory was based on `bdce223a`. Reconcile the local work in a clean checkout and record commit, dirty state and build identity beside every Development and Shipping build. |
| 19 | **Run the regression suite as a release requirement.** | The original planner and server suites were green with all 15 issues present. Run the new acceptance cases on changes, archive JUnit and coverage reports, and reject missing checks, unreviewed skips and failed recovery cases. |
| 20 | **Test an actual per-user upgrade and recovery.** | On a disposable Windows account, install 6.9.0, save a project, upgrade, reopen, repair and remove. Confirm one installed copy, preserved user files and working shortcuts. Repeat with a busy application. |
| 21 | **Rehearse failover with 15 real endpoints for a full show.** | Log connection aborts and distinguish a retryable standby refusal from a lost response. Exercise wired and Wi-Fi clients, simultaneous Whisper, Android backgrounding and reconnect. Measure headset latency and verify recipient isolation through promotion. |
| 22 | **Add a physical signal and control bench.** | Exercise NDI and Spout returns, ATEM, OSC, Companion, Art-Net, MIDI/LTC, camera controls and gamepad hot-plug on isolated equipment. Verify wrong-target prevention, tally, blackout, unarming, feed loss and recovery. |
| 23 | **Test two-PC shared-folder recovery.** | Interrupt a write on a disposable SMB share. Confirm independent edits merge, same-field edits preserve both copies, and a restart never promotes an incomplete file. Local simulations cannot establish these filesystem behaviors. |
| 24 | **Read back a populated offline packet and printed labels.** | The native schedule test exports the field guide before its 13 calendar entries are assigned. Issue a second populated packet, compare event, trip, cable, unit and task IDs after offline use, and scan printed labels through return and reissue. |
| 25 | **Extend page checks to persisted edits for every tool.** | Keep the route registry, then require each workflow to make a meaningful edit, reload, verify its downstream result, test invalid input and undo or recover. Prioritize lower-coverage modules and verify narrow windows, keyboard access and high DPI. |

## Crew rehearsal measurements

Each row is a separate 30-second TLS run against a temporary local database, with 60 revisions of a 573,201-byte workspace. The assertions check the intended recipients, sequence, duplicate delivery, final saved state and field receipts. Times are the 95th percentile in milliseconds. Audio counts refer to deliveries to recipients, including fan-out.

| Users and routing | Audio deliveries | Audio relay p95 | Channel text p95 | API p95 |
| --- | ---: | ---: | ---: | ---: |
| 15 overlapping all-call | 315,000 | 6.1 | 34.8 | 33.7 |
| 15 split channels | 217,500 | 6.8 | 33.8 | 35.6 |
| 15 with seven Whisper pairs | 21,000 | 7.2 | 32.7 | 34.5 |
| 25 across departments | 180,000 | 16.0 | 48.8 | 50.1 |
| 50 across departments | 675,000 | 65.6 | 111.7 | 117.2 |

The five TLS scenarios delivered 1,408,500 audio frames to the expected listeners. All five also passed shorter plain loopback runs. A separate 15-desk test saved simultaneous edits in 3.93 seconds with 47 stale attempts merged. The 25- and 50-user runs used department routing. They do not establish 50-way all-call capacity or headset latency.

**Intermittent result.** One repeat of the server suite saw Windows error 10053 while requesting the standby's initial HTTP 503 response. Two subsequent batches of 100 requests each returned all expected refusals. The full rerun also passed the failover test, with promotion in 4.05 seconds and recovery after a stopped worker in 4.36 seconds. The cause of the abort remains unknown. The table uses the complete rerun and excludes that single interruption from the 19 reproducible failures.

## Audit record

The comparison covered 1,174 tracked development and release paths from the Desktop checkout. After normalizing text line endings, the only difference before the audit was a generated cooker log. This comparison did not verify all Unreal content or prove the provenance of compiled C++. No source history, public release, user project or installation was replaced. The draft and public release state were left alone.

The browser repairs scoped three ambiguous form selectors and supplied missing dependencies to two legacy fixtures. The studio test can now use a synthetic drawing when no reference is supplied. The browser and server runs used synthetic data. Mail stayed on loopback. No commands were sent to production hardware.
