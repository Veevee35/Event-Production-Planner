# Event Production Planner test suite

Run from the repository root. Read the [6.10.0 audit and ranked changes](../../Docs/PlannerQA-6.10.0.md) for the baseline. The runner keeps going after a failure, writes separate logs, and exits nonzero for a failed, blocked or timed-out check. It never publishes a release, starts an installer, connects to a configured production server or uses a real booking.

## Repeat a check

On a configured Windows workstation, choose groups by name. Omitting group names runs all groups except the optional editor preflights. The full package run can take several minutes. Avoid concurrent heavy work when collecting timings.

```powershell
python -B Build/QA/run.py planner server restore recovery
python -B Build/QA/run.py browser mobile
python -B Build/QA/run.py load --tls --rounds 60
python -B Build/QA/run.py native bridge --render
python -B Build/QA/run.py editor --engine D:\UE_5.9 --superstage C:\UE_5.8
```

For this workstation, the ignored local launcher under `Saved/QA` supplies the release, mobile, Python and browser locations. It enables GPU tests, TLS, 60 rounds and the installed model converters. Check its version paths when preparing a new release.

```powershell
.\Saved\QA\Run-Audit.cmd
.\Saved\QA\Run-Audit.cmd planner server restore recovery
.\Saved\QA\Run-Audit.cmd editor
```

## Configure another machine

1. Use 64-bit Python 3.10 on Windows for the MSI library, Node.js 22.20 or a later 22.x release, and PowerShell. Node 24.21 also ran the audit successfully. The optional Companion SDK does not list Node 24 in its supported engine range. Use a private virtual environment for Python packages and install the locked QA dependencies.

   ```powershell
   python -m pip install segno cryptography pillow numpy opencv-python
   npm ci --prefix Build/QA --ignore-scripts
   .\Build\QA\node_modules\.bin\playwright.cmd install chromium
   ```

2. For mobile tests, put a JDK with Java 8 target support on PATH. Set `ANDROID_HOME` to an SDK containing `platforms/android-36/android.jar`. Pass `--mobile-lib` with the test dependency folder containing `okhttp-3.14.9.jar`, `okio-1.17.2.jar` and `json-20250517.jar`. See the [Android guide](../../AndroidCrew/README.md). The suite checks simulated ADB responses and never installs on a phone.
3. Use a packaged **Development** archive containing `Windows/LiveEventTest/Binaries/Win64/LiveEventTest.exe`. The default is `Saved/Packages/TSAV59Live`. Headless tests require its existing fixture gallery. The bridge includes an offscreen camera render and real hosted Crew test even without `--render`. It refuses the hosted test if port 8793 is busy. Use a build archive with synthetic examples only.
4. Supply a release root containing `Stage/<version>/Payload`, `Stage/<version>/manifest.json`, the staged installer inputs and `Release/<version>` with the MSI and SHA-256 file. Supply an older MSI for comparison. The installer checks work on a disposable mirror. Keep several GB of free space for copies. For installed converter checks, provide the Windows converter, Blender and a SketchUp sample template.

   ```powershell
   python -B Build/QA/run.py --render --tls --rounds 60 --installed-models --archive Saved/Packages/TSAV59Live --release-root Saved/WindowsRelease --previous Release/6.9.0/Event-Production-Planner-6.9.0-Win64.msi --mobile-lib AndroidCrew/out/lib
   ```

The environment variables `EPP_RELEASE_ROOT`, `EPP_PREVIOUS_MSI` and `EPP_MOBILE_LIB` supply the corresponding defaults. With no release root, helper checks exercise Development binaries and the installer group reports blocked. The launcher may use existing `PYTHONPATH` and `PLAYWRIGHT_BROWSERS_PATH` settings. Do not commit local configuration.

## Understand the results

Each run prints a new directory under `Saved/QA`. Its `results.json` is updated after every command. The final `junit.xml` contains one case per command, including any failing child names. Inspect `<group>-<name>.log` for individual assertions. Native tests print separate evidence directories with the real runtime logs. Keep local logs private. The runner uses temporary loopback credentials. Do not publish raw profiles or native session logs.

| Group | Coverage and how to interpret failures |
| --- | --- |
| `planner` | Node test discovery under ShowPlannerTests, TAP, seeded invariants and V8 coverage restricted to loaded planner JS. Read `not ok` entries and their expected and actual values. |
| `server` | Python discovery against temporary databases, HTTP, WebSockets, channel and crew roles, offline work, project lock, reports and failover. Skips fail the group. |
| `standby` | 100 separate POSTs to a disposable standby. Every response must be HTTP 503 with an error body. No hidden retry. |
| `docs` | Rebuilds generated material in Saved, verifies lesson references and exercises GitHub download states with simulated responses. |
| `browser` | Builds docs first. Runs browser, jsdom, codec, device and server integration scripts, six HTML fixtures, the route inventory and both persisted-edit checks. One assertion failure can fail the entire script. |
| `field` | Isolated 15-client TLS failover including Whisper, two-process shared-file recovery and a control bench with simulated receivers. See [FieldTrials.md](FieldTrials.md) for the physical checks. |
| `restore` | Chromium edits with the actual planner controls and a simulated host. Covers malformed backups, cancellation, stale revisions, locking, failed saves and export after failure. |
| `load` | All-call, split, seven private pairs and two department sizes. Use 6–600 half-second rounds. With `--tls`, an ephemeral certificate is trusted only by test children. Logs contain recipient counts and latency percentiles. Test stages are independent. |
| `mobile` | Installer, protocol, audio compile and mix, phone controls, monitor and video behavior. |
| `helpers` | Loopback SMTP, transfer ZIP and shared model formats. Add `--installed-models` for the local SketchUp and Blender converter checks. |
| `native` | Uses the official Phase2, Production, Events and Fixtures suites in an isolated mirror. Requires at least 17 headless scenarios or 63 with `--render`. Verifies shutdown, calendar, revision restore, runtime markers and fixture data. |
| `recovery` | Current and legacy practice shows plus ten damaged variants. Each rejection must identify the expected field. An unexplained exit is a failure. |
| `bridge` | Starts a fresh Unreal QA process per script. Checks alternate designs, collaborative changes, audio, LED, studio, native save/reopen, video and hosted Crew. No bridge URL is supplied by the operator. |
| `installer` | Version, checksum, source inputs, examples, compressed server content and existing MSI verifier. This checks upgrade metadata without changing an installed application. |
| `editor` | Optional compatibility and freshness checks. Never starts or rebuilds either editor. Run explicitly with both engine roots. |

## Maintain coverage

The browser run saves per-workflow outcomes in `persistence.json` and `planner-persistence.json`. The Operations tests exercise 65 editing workflows and nine separate session or bridge controls. The room tests cover 35 edits, including all 24 engineering views. Overview and the Engineering host are checked through backup, restoration and navigation. Private test doubles stand in for external services.

Run the 5.9 lighting and scene editor tests after building the editor target. On a test machine without a writable Zen cache use `Build/Test-TSAVLighting.ps1 -MemoryCache -TimeoutSeconds 520`. The separate 5.8 build uses `Build/Start-TSAVSuperStage.ps1 -Build -ValidateOnly`. Follow it with `Build/Test-SuperStage.ps1 -EditorSmoke -MemoryCache` on a workstation with the vendor plugin installed. Compatibility checks alone cannot confirm an editor launch.

The [route registry](coverage.cjs) maps each Operations, planner and engineering destination to one or more behavioral tests. [Navigation](navigation.cjs) compares this registry with the real controls, fails on missing or unexpected routes, checks both wide and narrow layouts, and watches for script errors, blank panels and unexpected saves. Inspect `navigation.json` for the per-visit inventory and related tests. A linked test file alone does not prove a particular behavior passed.

When adding a tool, update the registry and add a behavior test that changes the relevant data, checks a downstream result, reopens it and rejects an invalid input. Keep portable cases in `Build/ShowPlannerTests/*.test.js` and `Build/ShowServer/test_*.py`. Add native scripts requiring an isolated test room to `BRIDGE_TESTS`. The runner protects minimum test counts. Review these bounds when replacing or consolidating tests.

## Field sign-off

### Windows upgrade

Run `python -B Build/QA/disposable_upgrade.py old.msi new.msi` to verify an ordered pair without installing either package. For the actual lifecycle test, use a fresh local **EPP-Upgrade-QA** account in an isolated disposable Windows VM, with no existing installation and no redirected profile folders. Run the following command **only in that VM**.

```powershell
python -B Build/QA/disposable_upgrade.py old.msi new.msi --run-in-disposable-profile
```

The rehearsal installs the old MSI, confirms a locked launcher blocks replacement, upgrades, repairs and uninstalls. It prompts an operator to check the saved show in the production UI at each transition. It checks registration, both shortcuts and file hashes, leaves evidence in the disposable profile and stops at the first failure. Discard the VM after review. Repeat with 6.9.0 and the preceding release. Also check the interactive upgrade screen and desktop shortcut opt-out.

### Equipment and shared storage

Record build identity, operator, devices, signal routes, workload, expected outcome, actual outcome, evidence and residual issues for each trial. Use disposable shows on an isolated rig. The automated runner does not complete the following trials.

| Trial | Procedure | Required result |
| --- | --- | --- |
| Project migration | In a disposable Windows account, save a show in the previous release, upgrade, reopen, modify and reopen again, repair and remove. | One installed copy. Personal files survive. Shortcuts, examples, project and recovery history behave correctly. |
| Shared folder | Two physical PCs edit one synthetic booking. Drop the network during a write, reconnect, then edit the same field on each. | Distinct edits merge. The operator can recover both conflicting copies. No truncated file is promoted. |
| Crew | Pair 15 physical clients, change input and output devices, background Android, interrupt Wi-Fi, revoke a pass and restore a host. | Correct recipients, no unexpected open mics, old access withdrawn, stale video blanked and latency documented at the headset. |
| Production outputs | Route test patterns and timecode to isolated NDI, Spout, switcher, recorder, Art-Net and Companion endpoints. Interrupt feeds and rejoin. | Visible tally matches the receiver. No unsolicited Take or Cut. External cues stop when disarmed. Blackout and recovery match the test plan. |
| Operator controls | Change controller slots during camera and blocking rehearsal. Drag and dock windows across monitors with different scaling. Test keyboard-only recovery. | Focus, motion, controller ownership and unsaved changes remain correct. No stuck motion or unreachable dialogs. |
| Warehouse | Print real cable ends, case and asset labels. Scan pickup, swap, partial return, damaged item and reissue. Validate a populated offline field packet. | Codes scan on the actual stock. Identity survives movement. Quantities, outstanding repairs, task dependencies and exceptions agree after reconnect. |
| Visual review | Inspect native captures and receiver output at intended resolutions, including moving cameras, text, edge blends, gobos and individual LED pixels. | Document any flicker, smear, clipping, unreadable labels or color differences. Passing automation alone cannot certify visual quality. |
