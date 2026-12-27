# Running a multi-room show in 6.3.0

Use **Show Operations > Show & crew > Show caller** on a server booking. Connect each caller with a separate planner or administrator key. Choose the **Show caller** role on the desk. Crew members use their own booking-specific keys on a published field guide. See [the earlier caller guide](Caller62.md) for timings, alternate paths, presenter screens, scripts, replay and server rehearsal.

## Command center

Choose **Command center** above the clock. Select the tiles you need. Planner remembers this configuration on this browser for the current booking and account. The production clock and regular call controls remain available below the displays.

- **Program & preview** follows labels from the first switcher of the room linked to this booking. An open native caller reads simulator status about once a second, or twice a second during timeline capture. A connected manager panel can publish those labels for crew tally. The browser companion uses crew tally where available. Verify the correct switcher, channels and operator assignments before relying on the indications.
- **Local cameras** lists video inputs exposed by the browser. Choose a Program return and a Preview return from separate physical or virtual capture devices. Grant camera access when prompted. Rescan if device labels were hidden. The two feeds stay local and carry no audio. Labels follow the simulator or crew tally independently. The operator must patch the actual returns. Selecting a device never routes an external switcher. Use **Stop feeds** before disconnecting adapters or changing assignments. Where a desktop host does not expose video inputs, use a compatible browser over HTTPS.
- **Department readiness** displays online counts or replies to the current cue. Compare against your crew list. The roster reflects recently active show stations. A technician must join the live show and choose the correct department before Standby to be included in that call.
- **Intercom** reports microphone state and active speakers from the current booking. Open **Crew channels** and join with the correct identity. Use the matrix, activity and program shortcuts to make changes. For more detail see [Intercom controls](Intercom63.md).
- **Open incidents** summarizes the first four unresolved items. The incident log below retains assignments, status and resolution notes.

## Presenter check-in and microphone return

1. In **Presenter check-in & microphone return**, enter the same speaker name used in the rundown. Use distinct stage names when two people have the same name. Choose **Arrived** and **Record checkpoint**.
2. Choose **Next step** on the row to load the next checkpoint. Enter the microphone or pack label, such as RF 02, and record **Mic fitted**. A pack assigned to someone else in this booking cannot be assigned again until released. Confirm the physical label.
3. Record **Slides approved**, **Green room**, **Standby**, **On stage**, **Off stage** and **Mic returned** as they happen. The status is a human handoff, so record the actual checkpoint if one is skipped or needs correction. The next-step button fills the form. **Record checkpoint** commits the update.
4. Verify the mic has actually returned before selecting **Mic returned**. A new visit can start at Arrived. The current row stays keyed to that name. The board keeps up to 200 names and 24 recent entries per name. The production timeline records each checkpoint as well.

These checkpoints belong to the planner team. The field guide does not expose the check-in register. Recording a mic label does not scan warehouse stock.

## Playback and slide preflight

Select **Playback & slide preflight** on a planner desk. Add a cue first. The reference belongs to the chosen current or upcoming cue. It leaves the board when that cue leaves the rundown.

1. Choose a cue and enter a unique station name. Set target width, height, seconds and audio channel count. Enter zero to skip any irrelevant check. Set both dimensions to zero to omit the raster check. For a slide deck, set the output dimensions and use zero seconds and audio channels.
2. Choose a local MP4, MOV, WebM, audio file, PNG, JPEG, WebP or PPTX up to 2 GiB and select **Inspect file**. Review raster and aspect ratio, duration, sound layout and any warnings. The initial time target comes from the planned cue length. Change it when the cue also includes surrounding activity.
3. On the lead desk, choose **Set reference** and confirm the correct version. The reference records the file name, target settings and a signature derived from the ordered hashes of 4 MiB blocks. File bytes and local paths stay on the workstation. **Replace reference** clears reports for the old reference.
4. At each playback desk, inspect that station's local copy. **Same file** means the bytes agree with the approved copy. **Different file** can result from any edit or re-encode. **Share station check** sends the comparison and observed values to the planner team. Each station name keeps its latest result. Verify the report after a correction.
5. Resolve warnings on the actual playback system. A matching copy can still have the wrong aspect ratio or audio routing. A movie test verifies browser decoding of initial content. A browser unable to decode a file cannot approve it here. PPTX inspection reads slide part count, slide proportions and common embedded sound and video file names, without executing a presentation. Confirm fonts, external links, builds and embedded clips in the presentation software.

Duration checks allow a one-second difference. Aspect ratio checks allow one percent. Audio channel detection uses standard WAV headers or browser audio decoding for supported clips up to 32 MiB and three minutes. For longer MP4, MOV and M4A files the checker can also read nominal channel counts from supported single-track headers. Verify nominal counts and unknown or multiple tracks directly in the player. A local inspection never starts public playback.


## Multi-room overview

Create one booking for the general session and a separate booking for each breakout. Link each room to its own saved design where appropriate. Assign a different caller, crew keys, field guide, rundown and intercom to each booking. Use the regular booking selector to change which room you operate.

1. In **Multi-room overview**, check up to 15 other bookings. Set the transfer allowance in minutes and choose **Monitor selected rooms**. The current booking is always included. Previous selections are remembered locally for this booking and caller.
2. Check caller presence, active cue, selected path, next cue, estimated finish and unresolved incidents. The summary updates while open, normally every five seconds. **Refresh now** requests another reading. The monitor never operates a second room.
3. **Presenter transfers** compares matching names on active paths. Enter protected start times, reasonable durations and consistent names on both rundowns. If the keynote ends at 10:00, the same speaker appears at 10:08 in Studio B, and the allowance is 12 minutes, the transfer is four minutes short. Confirm room-to-room distances and adjust the affected timing directly.
4. **Equipment demand** compares scheduled booking windows in warehouse time and reports the peak combined requested quantity above known owned counts. It is a preliminary warning across selected rooms. It excludes undated bookings and does not resolve external rental coverage, spare allocation, service downtime or unrelated shows. Check the complete calendar before dispatching equipment.

## Conditional cue rules

Only planners and administrators can save rules. Start with **Arm on save** unchecked and use a disposable rehearsal booking. A department, matching incident and overtime threshold can be set independently.

- **Require replies** applies to each cue that targets the selected department. For example, choose Video. The server blocks GO until at least one Video station is online and all online Video stations have replied to the current Standby or Hold. An operator who joins after the call may be missing from the original target list. Review the targets before proceeding. Where permitted, a caller can supply a reason to override the readiness gate. This is logged on the production timeline. Early protected starts still require separate confirmation.
- **Source incident** uses the affected item field on a crew report. Enter the exact source label, such as Playback A, and an existing alternate path such as Interview. Arm the rule. A new or reopened unresolved incident with that item selects the configured fallback if present in the next uncommitted alternate block. Matching ignores capitalization. Arming checks existing incidents too. A crew report supplies the fault signal. No failure detection is performed on attached equipment. The change selects the active rundown path only. Verify all future blocks before committing a standby. The caller can choose another path with **Use path**. Resolving the incident never switches back automatically.
- **Overrun alert** shows a banner to joined show stations once the current countdown reaches the configured number of seconds past zero. Set zero to disable it. The rule does not send external notifications or alter the schedule.

Enter the trial conditions and choose **Simulate draft**. Confirm the proposed effects, then enable **Arm on save**, select **Save rules** and confirm. To stop, choose **Disarm now**. The action clears the configured rules. Review the current path separately because a previous selection stays in effect. Automatic rules never issue GO, change the hardware switcher or send DMX commands.

## Practice check

Use two planner accounts and two field accounts on temporary bookings. Run a shared speaker through check-in, change the playback file on one desk, trigger a source incident before the alternate block, and try GO before and after a Video reply. Confirm that the other room's calls stay independent. Confirm feeds stop when leaving the caller. Test real capture devices and actual playback software on the intended computers before the event.
