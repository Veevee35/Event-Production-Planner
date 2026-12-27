# Broadcast desk

Open **Show Operations > Broadcast** in the Windows application. Start in a rehearsal copy of the room.

| Tab | What changes | Where it lives |
| --- | --- | --- |
| NDI inputs | The input and route for one virtual screen | Open room |
| Graphics | Title templates, logos and cue links | Selected booking |
| Shot director | Preview or Program, only after confirmation | Open room |
| Stream & record | Capacity assumptions and encode list | Selected booking |
| Output canvases | Four framing presets and key assignments | Selected booking |

The open room can differ from the room linked to a booking. Check the room name and switcher before confirming any route or cut. **Save the room** to keep its changes. Booking edits use the regular save and team sync workflow. Picture previews and tracking controls stay local.

## 116. Bring an NDI feed into the room

1. Start a video sender with an identifiable host and source name. Check the receiving computer has a working NDI runtime and can see that sender on the intended network.
2. Open a room containing a switcher and a virtual LED wall, projection screen or confidence monitor. In **NDI inputs**, choose the room switcher and **Scan network**.
3. Choose the sender. Check the display name, current route and canvas status. Avoid feeding an output back into a camera or screen that contributes to the same output.
4. Choose **Patch NDI** on that row and confirm **Apply route**. The switcher assigns an independent route for that screen. Program, Preview and the shared Aux assignments keep their current inputs.
5. Scan again to check decoder status. **Available** means discovery succeeded. **Playing** means the local media player is running. Inspect the moving picture on the screen for correct content, mapping and delay.
6. **Follow Program** returns a display to the selected switcher’s Program bus. To reverse the last patch and recover the earlier route, use Undo in the room. Save once satisfied.

If the sender drops out, check the sender and network, scan again and reapply the patch if necessary. Unlock the show, switcher or display only when authorized. A changed route requires a fresh review. NDI reception depends on local discovery and decoding. A sender name in a saved room cannot guarantee availability at another venue.

## 117. Prepare and recall graphics

Choose **Graphics > New graphic**. Pick Lower third, Name key, Sponsor, Countdown or Banner. Enter the speaker or title and optional second line. Set accent, alignment and entrance. A zero duration holds a title until cleared. Countdowns require a positive duration. **Sponsor > Choose sponsor logo** saves a reduced copy of a PNG or JPEG in the booking. Use artwork approved for sharing with booking editors and exporting in layouts.

- **Manual** lets you play, replay or clear the selected key.
- **Calendar** links are rehearsed by choosing the schedule entry and **Recall**.
- **Show caller** links are available when connected to the production server. Pick the current or upcoming cue from **Rundown link**. Each cue accepts one graphic. Recheck links after replacing or reimporting a rundown.

Choose **Follow GO** in Graphics or Output canvases. The open view checks the caller about once per second. A linked Go uses the caller’s elapsed time. Standby, Hold, Cancel and unlinked cues return the following preview to clean. A connection error stops following and clears the preview. **Stop following** restores manual control. Following never issues caller commands. Check timing separately where frame accuracy is critical.

**Alpha PNG** exports the selected key on transparency at 1920 × 1080. **Browser source** writes a self-contained animated HTML file for a compatible browser layer. Reload the file to play from the start. The file runs independently of the caller and contains no rehearsal picture. Inspect typography and timing on the receiving system.

## 118. Direct a shot from blocking

Add virtual cameras to the switcher and place performer marks on the room timeline. In **Shot director**, choose the switcher and **Read room**. Choose the performer or select **Manual XYZ mark > Set mark** and enter the location of the performer’s feet in centimeters. Set height, desired framing and minimum hold.

While tracking, the desk compares subject position with camera direction, lens angle, recent shots and observed time on Program. A recommendation can favor holding the current shot. The timer starts when the desk observes a Program change. The hold influences recommendations and leaves the operator free to override. Use **Pause tracking** to inspect a moment.

The diagrams estimate a 16:9 composition. Inspect real Preview for headroom, scenery, focus and movement. Choose **Preview > Cue Preview** to cue a camera. Review affected displays and any active NDI Program sender, then choose **Review cut > Cut Program** to take the cued camera. A changed room or bus requires a fresh review. This operates the virtual switcher and does not issue a physical switcher command.

## 119. Budget bandwidth, disk and sessions

**Stream & record** starts with sample rows for a redundant stream and one Program recording. Edit or remove those rows to match the show. Under **Capacity**, enter sustained bandwidth left after other traffic, actual free disk space, program and overrun minutes, margins and tested encoder concurrency at the planned resolution and codec.

Use **Add encode** for each destination or feed group. Enter video in Mbps, audio in kbps and the simultaneous feed count. Primary or Backup counts one copy. Both counts two independent copies, including two encoder sessions per feed. Record copies add disk use. Stream copies add upload on each selected path.

- Multiply video Mbps plus audio kbps divided by 1,000 by the number of feeds.
- For recordings, multiply the resulting Mbps by total seconds and copies, then divide by 8,000 for decimal GB.
- Add storage reserve and network margin to the respective requirements. Divide all concurrent sessions by sessions per unit and round up for encoder units.

For example, a single 50 Mbps recording with 320 kbps audio for 120 minutes plus 20 minutes overrun needs 52.836 GB before reserve, or about 60.76 GB with 15% extra. Four such cameras require about 243.05 GB with reserve. Check warnings, **Export CSV** and rehearse the real equipment under load. The plan estimates resource requirements. It never starts encoders, writes recordings or tests an uplink.

## 120. Compare four deliverables

Use **Output canvases** to preview one source in four layouts. Start with **Test card**. **Load picture or clip** accepts a local PNG, JPEG or supported WebM, MP4 or MOV clip up to 64 MiB. Codec support varies. Clips preview muted. **Grab still** samples one active Program, Preview, Aux 1 or Aux 2 image at up to 960 pixels on its longest edge. If there is no picture, check the bus, camera or media playback in the room. Changing tabs restores the test card.

Choose **Frame** on the desired canvas. Broadcast stays at 16:9 and Vertical at 9:16. IMAG and LED accept custom aspect ratios. Each side must be 128–8192 pixels and the total must fit within 16,777,216 pixels.

- **Cover** fills the frame by cropping. **Contain** at 1× keeps the entire picture.
- Zoom up to 5×. Set horizontal and vertical focus to 50% for a centered picture.
- Choose **Follow preview** to use the current Preview key or Follow GO, **Clean** to omit graphics, or one saved key to keep a separate selection.
- **Save output** and compare all four frames with **Safe guides** enabled. The guides stay out of exports.

**PNG** captures one composed image at the chosen canvas size. Increasing the export size cannot restore detail from a small source. **Export layouts** writes JSON with the four recipes and graphic definitions. Pictures and clips stay on the local computer. These previews and handoff files do not launch four live video transmissions.
