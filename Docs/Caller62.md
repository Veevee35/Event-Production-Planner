# Running a show and rehearsing the server in 6.2.0

Use **Show Operations > Show & crew > Show caller** on a shared booking. A planner or administrator selects the **Show caller** workspace to operate the rundown. Give each field monitor its own technician key for that booking. Publish a current field guide, sign in to the server from each monitor and select **Join live show**. Verify names and roles in **Crew online**.

## Time a segment and protect a deadline

1. Enter a cue title and choose the departments that need to respond. Open **Duration, speaker, alternate path & protected start**. Enter minutes and presenter. Decimal minutes are accepted. Use zero for a simple instruction. Choose **Add cue**.
2. Use **Timing** on an upcoming row to revise the duration or presenter. Set a protected date and time for a hard start. Enter it in the time zone of the desk you are using. The server stores that instant and each monitor displays it in its own local time. **Append schedule events** copies the booking's warehouse times into titles and copies durations up to one day. Set protected starts separately.
3. Check **Projected finish**. Untimed instructions take zero planned seconds. A running segment contributes its remaining time. A pause or overrun moves later estimates. A protected row shows either waiting time or the amount to cut. If several starts conflict, the summary shows the largest single adjustment. A missed protected start stays visible while the estimate for subsequent work uses the current time.
4. Send **Standby next**, check replies, then choose **GO**. A timed GO starts the countdown and identifies the speaker on stage. Putting the next cue on standby leaves the current segment on screen. **Hold** pauses the running segment when applied to it. A subsequent GO resumes it. Canceling a standby leaves the earlier segment in progress. Calling a protected cue early asks for confirmation.
5. Use **Timing**, **Remove** or **Move up** to recover time. Predictions never shorten a speaker's slot, send a GO or edit the booking calendar on their own. Starting a manual clock replaces the visible timer. Use the segment timer for automatic pause-aware projections.

### Rehearse an alternative

Enter a film cue with path **Main**. Immediately below it, enter one or more replacement cues with path **Interview**. Leave the following cue's path blank. Blank rows always run and separate blocks of alternatives. Path names are case-sensitive. Set **Active path**, choose **Use path** and check the next call and finish time.

At **Standby next** the caller confirms the selected path. That action discards the other alternatives in the current block and commits the selected sequence. Later blocks remain editable. If the path has no matching entry in a block, the next common cue is proposed. Review the name before confirming. The caller chooses the path after hearing the operator's report, without any connection to automatic equipment fault detection.

## Prepare presenter monitors

On each field monitor, open **Presenter display**. Keep a trusted crew member in control of the field account. Exiting the display returns to the field guide for that account. Use a dedicated output or browser screen and keep unrelated applications off the presenter monitor.

- The display shows the running presentation, speaker, countdown and next segment. A plus sign indicates overtime. A lost connection blanks the display after four seconds without a successful update.
- **Full screen** requests browser fullscreen where supported. **Hide controls** keeps a clean view in an embedded window. Tap the display to bring the controls back. **Mirror glass** flips that monitor's text for a teleprompter mirror.
- At the desk, expand **Presenter messages & teleprompter**. Choose one or more online monitors. Add a short message for those screens. Keep it concise and check that it fits on the smallest device. Other field accounts cannot read the message or script. Planner and administrator accounts can.
- Paste a script or choose **Import TXT** to open a plain-text file. The script limit is 48,000 characters. **Send to screens** replaces the recipients and their current message and script. Editing the text alone changes the local draft. Replacing a script returns to the beginning. Changing only the message keeps the current position.
- Set a pace between 10 and 350 words per minute. Choose **Roll** and check the highlighted word. Pause, change speed, reposition the slider or rewind from the desk. Each screen follows a common word position derived from server time. Different screen sizes can wrap the same text differently. Check the pace in rehearsal.
- **Clear all screens** withdraws the message and script. Sign out field accounts after use. Unsent changes in the desk editor are temporary. Preserve your original script separately.

## Review the production timeline

Open **Production timeline & replay**. The server timestamps live instructions, acknowledgments, incidents, clock and script-control actions, path choices and calendar changes. The timeline omits script text, private presenter messages and intercom media. Administrators and planners can review events. History is kept in the server database for roughly 50,000 recent events per booking. Removing a booking also removes its live timeline.

To capture simulator activity, link the saved room to the booking and open the same room on the caller's PC. Select **Capture linked room**. The caller samples the in-app switcher bus labels and input names, lighting stack cues, pause state, blackout, blind and master approximately twice a second. A change produces a timestamped event. Only summarized names and states are logged. Close capture when done. Leaving the caller tab or changing its workspace stops capture. A different project, loss of the desk bridge or a server error interrupts capture. Very short changes between samples may be missed. Verify that labels are appropriate to retain.

Use **Refresh timeline** after the rehearsal. Move the slider to an event or choose **Replay**. Playback shows the latest cue and recorded system state, plus recent events at the selected time. Adjust speed up to 60× for a long review. Replay has no live output. **Timeline CSV** exports the loaded events with UTC times for review. This is a state history, without video frames, recorded speech or raw DMX data.

## Test server capacity in isolation

Extract the complete server kit to a writable folder. Use Python 3.10 or newer. In that folder, run `python -B rehearse.py --gui` for the controls, or use the command line below. The optional desktop window uses Tkinter. The command line also works on systems without it.

```powershell
python -B rehearse.py --users 15 --mics 15 --seconds 60 --loss 0 --interruptions 0
python -B rehearse.py --users 25 --mics 6 --seconds 300 --loss 2 --interruptions 3
python -B rehearse.py --users 100 --mics 3 --seconds 30 --loss 1 --interruptions 1
```

The generator starts a temporary HTTP and WebSocket server on the same computer. It creates a disposable database, individual synthetic accounts, a booking and a field guide. It has no option for a live host or database. Use a separate computer during live events because the simulator consumes CPU and storage.

Select 15 to 100 virtual users, 1 to 15 active microphones, 5 seconds to 24 hours of traffic and 0 to 50 percent simulated upstream loss. Each microphone attempts 50 numbered PCM frames per second. One director talks and listens across six departments. Other stations use one department each. All participants receive group texts. Planners save and poll, and field accounts load guides and retry submitted reports. Each interruption closes a desk's HTTP and intercom connections between traffic periods, commits an edit, waits 300 ms, then verifies the restored desk and its missed change. The maximum is 100 interruptions with at least five seconds of traffic per interruption.

Open the HTML report in **Rehearsals** or the folder chosen using `--output`. Each run also writes JSON. **Passed** means the requested deliveries, reconnects and database checks succeeded. Read the median, 95th percentile, 99th percentile and maximum separately. **Review pacing** means the generator missed more than one send interval per hundred generated intervals. Recheck on an idle machine. **Failed** and **Stopped** reports are partial.

Use the same `--seed` for comparable simulated loss. The generator deliberately omits selected audio frames before transmission. Expected deliveries exclude those frames. This simulates missing microphone input. It does not reproduce network retransmission, TLS overhead, real audio playback or venue wireless interference. Rehearse on the actual venue network and headsets before relying on a production configuration.
