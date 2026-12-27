# Hardware and playback in 6.4.0

Open **Show Operations > Show & crew > Show caller > Hardware & playback** with a planner or administrator key. The same panel is available through **Show caller** in the web companion. Check the booking ID above the tabs. A technician's field key cannot operate this panel.

## Rehearse before connecting

Start in **Simulation**. Set preview, try a transition, test a Companion key, simulate an OSC press and check the two sample players. These examples stay on your desk. A practice GO changes the example only. The training clock can follow a recorded rehearsal. Selecting a real MIDI or audio input requires separate local device access.

**Connect devices** joins the selected booking's device reports. An active caller can enable two separate controls for up to 15 minutes each. **Enable remote keys** lets the paired Companion instance or configured OSC sender request live cues, mute the current mic or open activity on this caller. **Arm outputs** enables switch and player commands. Disarm both before changing desks or shows. Verify the actual device state after a command. An interrupted command can reach the device even when the confirmation is lost.

If backup caller protection is enabled, only the designated primary can authorize controls. After a takeover, the new caller must deliberately reconnect and re-enable control. Pending buttons have a short expiry and device reports time out after about 2.4 seconds. Device status and commands live in memory on one active server worker. Review routing after a restart, network interruption or worker change. Keep physical controls accessible.

## Prepare the optional bridge

Use the complete matching **PlannerServer.zip** in a separate folder on a control computer. The Production Server itself needs no new Node packages. For the optional bridge use Node.js 22.20 or a compatible newer 22.x. Run the following examples from the extracted kit. Change the example address and booking ID to match your rehearsal workspace.

1. Create a separate planner account for the bridge. Store its key on one line in the local file `edge.key`. Protect the file, keep it out of project archives and remove access when the show ends.
2. Confirm that the control computer trusts the Production Server HTTPS certificate. If the server uses a private CA, set `NODE_EXTRA_CA_CERTS` to the trusted CA certificate path before running the command.
3. Begin with a simulated switcher and disposable booking.

```text
node showbridge64.cjs --server https://planner.example.invalid:8791 --show hall --key-file edge.key --simulate --write --companion 16301
```

This command simulates the **switcher only**. Companion and OSC controls can still call live cues on a connected, enabled desk. Keep the process running. Stop it with Ctrl+C before changing configuration. Use one adapter per booking. Companion runs on the same computer as the bridge. Players and the caller can run on separate computers.

## Connect a Blackmagic ATEM

Install the optional switcher library next to the bridge. Start in monitor mode. In this example the switcher is on a private control network.

```text
npm install --no-save --package-lock=false atem-connection@3.11.1
node showbridge64.cjs --server https://planner.example.invalid:8791 --show hall --key-file edge.key --atem 10.15.0.30 --me 1
```

1. Choose **Connect devices > ATEM**. Confirm the selected one-based M/E and compare Program, Preview and transition state with the switcher. A status update is sampled several times a second. Short transitions may finish between reports.
2. To use physical tally, designate one publishing caller. Select **Use device tally in command center and crew channels** and match the long input labels with **My camera** on each operator's headset panel. Check both preview and program indication. This follows the selected M/E buses. Key, downstream, aux and nested-source tally may differ. The panel receives labels over the bridge. Use the separate camera capture tiles for actual video.
3. When switching is authorized, stop the monitor process, restart the same command with `--write`, then choose **Arm outputs** on the active caller. Enter a switcher source ID and choose **Set preview**. Check the preview return before confirming **Cut** or **Auto transition**. Auto uses the switcher's transition configuration. The adapter checks the expected program and preview IDs again before dispatch.
4. Check the resulting program return. Disarm when finished. Disabling the tally option hands tally back to the normal Show caller source. A missing or stale physical signal clears the device indication.

## Connect Bitfocus Companion

The kit includes a source module for local development use. It is not a published Companion catalog package. Use a Companion host that supports the Node 22 module runtime and the 1.15.1 module API.

1. Place the `companion64` subfolder from the kit in your local Companion development modules folder. Keep its internal `companion/manifest.json`, `companion/HELP.md`, `index.js` and `package.json` together.
2. Open a terminal **in that module folder** and run the following. The module is plain JavaScript and loads directly after dependency installation. The test checks syntax and validates the manifest.

```text
npm install
npm test
```

3. Configure Companion's development modules location to the parent of that folder, reload the modules or restart Companion and add **Tenth Son / Event Production Planner**.
4. Start the bridge with `--companion 16301`. Set the local port and the temporary pairing token printed in the bridge window. This token changes every time the bridge restarts. Never put the planner account key into the Companion configuration.
5. In **Hardware & playback > Companion**, select **Enable remote keys**. Check the enabled feedback, cue name and phase. Add presets or map **Standby next**, **GO**, **Hold**, **Cancel**, **Crew activity** and **Mute microphone**. Use single presses on button down. Mute never opens a mic. Connect the correct booking's Crew channels on the receiving desk.
6. Rehearse on a disposable cue. Check the caller display after every action. Protected starts, alternate branch choices and readiness overrides require the ordinary on-screen controls. Feedback includes cue phase, enabled state, microphone state, a matching pair of playback file digests and simulation status. Variables also expose program, preview, timecode and the last remote action.

## Exchange OSC messages

Add the following options to the same bridge command. Substitute the control computer's own IPv4 address and port for the listener and the console's IPv4 address and receiving port for the peer.

```text
--osc-listen 10.15.0.20:9000 --osc-peer 10.15.0.31:9001
```

The options above send feedback only. OSC uses UDP without authentication. Keep it on a controlled device network. To accept input from the configured peer address, also add `--osc-input`, then enable remote keys on the intended desk. Use **OSC** to inspect the last accepted input address and outgoing feedback. The bridge accepts individual OSC packets with one integer or float argument of 1. It ignores release values, bundles and unmapped controls.

| Default input | Desk action |
| --- | --- |
| `/epp/standby` | Standby next cue |
| `/epp/go` | GO with caller safeguards |
| `/epp/hold` | Hold |
| `/epp/cancel` | Cancel |
| `/epp/activity` | Open crew activity |
| `/epp/mute` | Mute this caller's microphone |

For a console with fixed OSC addresses, add `--map buttons.json`. The following example changes two inputs. Keep each address unique.

```json
{"go":"/desk/key/1","hold":"/desk/key/2"}
```

Changed status is sent as one OSC string per address. Monitor `/epp/phase`, `/epp/cue`, `/epp/program`, `/epp/preview`, `/epp/code` and `/epp/last`. The timecode feed is sampled from the remote-enabled desk for display. It cannot serve as a synchronization source. A newly observed GO sends the cue title to `/epp/fired` after the initial snapshot. Feedback samples can miss rapid successive changes. Verify recovery using live status.

## Chase a rehearsal timeline

1. On the rehearsal desk, open **Production timeline & replay > Refresh timeline**. Confirm there are recorded events.
2. In **Hardware & playback > Timecode**, start with **Training clock**. Select **Start clock**. Set the current frame as zero on the rehearsal slate, then enable **Chase rehearsal timeline**. Check that the recorded event display follows the clock. This updates the existing replay position without firing cues or controlling live devices.
3. For MIDI, select **MIDI quarter frames**, choose **List inputs**, approve MIDI access and select the source. The decoder reads complete forward quarter-frame cycles and applies the two-frame timing compensation to the chase position. Use a compatible browser over HTTPS if Web MIDI is unavailable at a desktop station.
4. For LTC, patch a dedicated interface input, select **LTC audio**, choose **List inputs** and select the correct input and frame rate. Approve microphone permission and start the clock. Keep LTC out of headset and program mixes. The decoder reads a clean forward biphase signal. Supported LTC rates include 24, 25, 29.97 drop-frame, 30, 23.976 and 29.97 non-drop. Select the exact source speed.
5. Compare incoming elapsed time against the desk's monotonic clock. Drift includes capture and browser scheduling jitter. Signal loss suspends chase and recovery follows the current timecode. Reset zero after a jump or midnight wrap. Stop the clock to release the input. This is a rehearsal tool with browser timing limits.

## Prepare two independent playback stations

1. Use separate planner accounts on two stations. Select the booking, open **Hardware & playback > Connect devices > Playback pair > Run a player on this desk**. Select A or B and load the matching local file. Choose a browser-playable file up to 2 GiB. The status shares the clip name, duration, ordered block digest and playback position. The file stays on its station.
2. Test each local player, then rewind and pause. Select **Register player** on each desk. Patch the two local displays into separate physical switcher inputs. Use **Full screen** and check scaling and audio routing. The local preview starts muted. Confirm that automatic browser playback is permitted and the correct sound feed reaches the mixer.
3. On the caller desk connect devices, set **ATEM input A** and **ATEM input B**, and set a tolerance in milliseconds. Check that the copies match. Arm outputs and choose **Play both**. The server queues one common target start for both stations. Compare the running positions and actual outputs. Browser scheduling, network delays and local playback buffering can affect alignment.
4. To correct a drift, first ensure B is off program. **Align B to A** seeks the backup toward the current estimated primary position. Compare both outputs again. **Pause both** affects both transports. A mismatched digest blocks paired start and alignment.
5. To transfer, check that A is the program input and B is running within tolerance. Confirm the correct backup picture and audio, then choose **Take backup B**. This requests a direct program input change on the selected writable ATEM. Check the return before stopping or repatching A. A loss of A allows a short 15-second transfer window after a recently aligned pair. The backup must still report the same running file. Use the physical switcher and player controls if the bridge or status link fails.
6. Stop and release each station. Disconnecting remote controls leaves current playback to the local operator. Navigating away from the caller page closes its local player.

## Verification boundary

The development checks exercise synthetic LTC and MIDI streams, the ATEM control interface against simulated state, the Companion module against a local test host, real loopback OSC packets and two browser players with synthetic media. Verify switcher firmware, physical console buttons, device permissions, real timecode input, timing, audio and backup routes on the actual production equipment.
