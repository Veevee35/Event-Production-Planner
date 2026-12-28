# Event Production Planner for Windows

## Start your first event

Choose **First event** in the event builder or **Build > First event** in the Windows app. Follow the highlighted controls in **Advanced start** to build the [500-seat opening](FirstEvent66.md). Program a 120 BPM chase in **Light Show** and store the camera cuts in the **Video switcher**. Play the opening to hear the rock track as the host walks to the microphone. For screen IDs and LED port maps open **Video switcher > Screens > Test patterns**.

## Upgrade to 6.10.0

Save your show and close Event Production Planner before running the MSI. Setup stops if the installed application is still in use. Wait for the app to close and run the upgrade again under the same Windows account.

Choose **Upgrade** once. Setup replaces the installed program files, including the Unreal runtime. Launch from Start, open a show and look for **Crew** next to **Show planner**.

Open the [illustrated introduction](Start-Here.html). In Show Operations or Show Planner, press **Ctrl+K** to find a tool, record or lesson. Choose **Guide** to follow the steps beside the current tool.

## Start with the new production tools

| Where to start | What to do |
| --- | --- |
| [Workspace](Workspace65.md) | Choose a role and mode, arrange dashboard widgets and restore a Windows desk layout. |
| [Network and intercom](Comms65.md) | Check each station, tune playback and microphone levels, rehearse a gateway change and trace interruptions. |
| [Design studio](Studio65.md) | Scale a venue drawing, place scenic pieces, cue audience reactions and prepare images and clips for the client. |
| [Broadcast](Broadcast65.md) | Route an NDI source, cue graphics, review a camera cut, estimate recording capacity and frame outputs. |
| [Advanced planning](Planning65.md) | Generate a booking and room, compare equipment, model delays, estimate labor and issue a production book. |
| [Server reliability](Reliability64.md) | Assign a backup caller, check revisions, resolve edits and run a distributed rehearsal. |
| [Crew communications](Intercom64.md) | Route by role, create a huddle, set director priorities, pin messages and transfer duties. |
| [Hardware control](Hardware64.md) | Rehearse ATEM, Companion, OSC, timecode and paired playback. |
| [A/V systems](AV64.md) | Plan receiver maps, blends, fiber paths, sync and cooling. |
| [Tour management](Company64.md) | Link stops, reuse venue notes, reconcile a rider, model profit and transfer a production. |
| [Workstations and web companion](Readiness63.md) | Monitor a rehearsal, use a phone, schedule tests and rehearse recovery. |
| [Crew audio](Intercom63.md) | Recover listening, review the matrix and check program, IFB and tally. |
| [Spatial studies](Spatial63.md) | Trace a survey, review seating, simulate wall faults, plan shots and resolve clashes. |
| [Multi-room show](Caller63.md) | Arrange the command center, check presenters and media, monitor rooms and choose fallback paths. |
| [Company workflows](Workflow63.md) | Compare room turns, reuse standards, plan equipment renewals and review results. |
| [Design desks](Design62.md) | Use Share layout to publish selected equipment, programming, cables and media, restore an item or lock the booking. |
| [Intercom controls](Intercom62.md) | Check headsets and call lights, recall channel presets and configure local control keys or an audio bridge. |
| [Show caller and rehearsal](Caller62.md) | Project the finish time, choose a branch, run a presenter display and review recorded events. Run a disposable load rehearsal before doors. |
| [A/V engineering](AV62.md) | Size a processor, export wall tests, check camera geometry, compare fixture patching and review switch counters. |
| [Installation and return](Design62.md) | Issue a drawing, reconcile field changes and build the strike sequence around shared cases and trucks. |
| [Purchasing](Purchasing62.md) | Review demand and costs with the warehouse lead before deciding what to buy or retire. |

## Run a connected show in 6.5.0

Update every desk, the host and each field page. See **Resilience.md** and **Intercom.md** in the extracted server kit. The optional failover setup uses two workers and one authoritative witness. A second gateway provides an alternate listener. The witness must stay online. Keep a tested backup and a separate crew communications path.

1. Open **Show Operations > Project & sync > Production server** as an administrator and expand **Live server dashboard**. Check connected accounts, latency, server resources and voice queues. If the desk disconnects, wait for **Offline / draft saved** before closing. Reconnect with the same key. Review competing edits before replacing local work.
2. On the shared booking, open **Show & crew > Show caller**. Choose your operator workspace. The caller can append schedule events or add cues and choose departments. Other desks and phones can select their role and follow the relevant rundown. Field users need a published guide and must select **Join live show**. Keep the page open. Crew presence expires when the station stops checking in.
3. Set minutes and choose **Start** for a countdown or zero for elapsed time. Send **Standby**, verify the expected people appear and wait for **Ready**. Use **GO**, **Hold** or **Cancel** as appropriate. Check who replied and when in previous calls. These are crew messages. They never fire hardware. A disconnected station can miss a call. Confirm critical cues over intercom.
4. Report an incident from a field asset, line or task, or enter the object manually. Select the open incident at the desk and assign an online operator. The operator records progress, then enters the resolution and selects **Resolved**. Live commands require a connection and are never retried as offline cues.
5. In **Crew channels**, open audio setup to choose supported devices, tune the channel mixer and detach the beltpack. Delegate priority carefully. Use one account per operator.

## Collaborate in the room

Distribute a copy of the same saved room to both planners. Open **Show Planner > Share layout**, sign in separately on each desk and choose the same booking. The room ID and object IDs must match. Claim an unlocked object, move or rotate it in the Unreal view, and finish the drag. Each desk checks for shared edits while the planner window remains open. The list uses colors and names to identify holders. Release each claim when finished.

A claim controls publication. It cannot prevent someone from moving a local copy. For divergent positions choose **Use shared** or claim the object and explicitly choose **Send local**. Local undo is available. Check related cables, rigging, seats and focus, and save each local project. Use **Design revisions** to exchange supported equipment changes, fixture programming and the cable plan. Publish media separately. Exchange a new room file for venue, seating, camera or imported geometry changes. Rehearse on a disposable copy before using a live design.

## Engineering and warehouse tools

- **Show Planner > Engineering** adds Design options, Survey, Projection, RF and measured audio studies. Follow **EngineeringTools.md** for file formats, assumptions and calibration. Save the original configuration before recalling an alternative.
- **Warehouse > Substitutions** compares confirmed reservations with dated free stock, comparable output, power, dimensions, mass, interface and per-show rates. Fill in product profiles first. The approved swap overrides reservation quantities only. Review the room, budget, pick list and paperwork afterward.
- **Warehouse > LED cabinets** uses walls from the latest gear refresh. Select a wall and cell, scan a matching tagged cabinet and enter its batch. Fault reporting removes and quarantines that asset. Use **Maintenance** for a repair ticket and inspection. Physical checkout is separate.
- **Trucks & field > Load-in** starts with room tasks. Set access time, crew count and unload minutes per case. Link tasks to cases, work areas, leads and prerequisites. Review the proposed order and truck warnings before adding entries to the calendar.
- **Financials > Forecast** includes actual and open labor, overtime, bill and rental commitments, inventory rates, expense estimates, remaining costs and reserve. Check amounts without rates. Allocate cost and revenue to departments. **Analytics** uses these figures, recorded parts, staff time, dated reservations and stock profiles to estimate utilization and investment returns. Keep actual receipts and invoices as the source for financial records.

## Pair a phone and rehearse a camera cut

Open **Crew** next to **Show planner** in the 3D viewer, from **Build > Crew** or on **Build your event**. The built-in server shares one local booking's crew room. Your calendar, budgets and 3D project files stay local. Use the separate Production server below for shared planning.

1. In **Show**, select the booking, use **Link saved show** or choose **New show**. Close any separate practice room. For printed cards, choose the PC's **Wi-Fi / LAN** address on the crew's private network. Keep that address stable and allow crew devices to reach TCP 8793.
2. Choose **Start server**, confirm the show and choose **Pair phone**. Enter one person's name, access period and channels. Enable **Allow this person to start Whispers** if needed. Choose **Create pairing code**.
3. Use **Copy info** to email the full invitation privately to that person, or **Save QR card** to save a PNG in **Exports** and print it from Windows. Each contains a personal key. Issue a different one for each operator.
4. On **EPP Crew 0.3.0** for Android, choose **Scan pairing code** or copy the invitation and tap **Paste pairing info**. Check the address and tap **Connect**. On another Windows desk, choose **Join crew server**, paste the invitation and choose **Connect**.
5. On the host choose **Open comms** or **Pop out comms**. Join voice, enable your mic and check both sides on Production with headphones. In **Crew access**, adjust channels and **Allow Whisper**, then **Apply**.
6. Open the matching 3D room and put different shots on Program and Preview. In **Crew**, choose **Refresh**, select the **Camera switcher** and turn on **Rehearsal mode**. Keep the host and room open. Only one switcher can publish per booking.
7. On Android, open **Monitor**. Compare **Program**, **Preview** and **Multiview**. Double-tap a tile to enlarge it. In **Camera**, enter your source label and tap **Set**. Make a **CUT** on the PC and check the picture and tally. Clear custom **Video sources** addresses to follow the desk. Pictures can lag and carry no sound. Use intercom for audio and the desk for timing.
8. Turn **Rehearsal mode** off to end video while keeping intercom running. When finished, disconnect the phone and choose **Stop server**.

**Reuse a card.** Restart the same show on the same PC, Windows account and LAN address. Scan or paste again until the key expires or is revoked or replaced. In **Crew access**, choose **Show code** to reprint a card, **Replace code** to invalidate the old one and issue a new one, or **Revoke access** to remove access. Codes issued in 6.9.0 need replacement before they can be displayed again.

**USB test with one phone.** Connect a data cable and authorize USB debugging on your trusted PC. The Galaxy S24 Ultra kit's **Install-S24** installs the Android app and prepares forwarding. Alternatively, use Android Platform Tools to run `adb reverse tcp:8793 tcp:8793`. Select **USB** before starting the server and leave the cable attached. Remove a manual rule afterward with `adb reverse --remove tcp:8793`.

## Talk to the crew

Upgrade the separate host too. Back up the Operations database with the server's backup command. Stop the old server, extract the new **ShowServer/PlannerServer.zip** into a fresh folder, then start it with the original database path and HTTPS settings. Existing accounts and bookings carry over. See the enclosed README for setup and rehearsal checks.

1. In **Show Operations > Project & sync > Production server**, sign in and select a booking. Publish a field guide before inviting technicians and warehouse staff. They can join from the booking page on their phones. Clients cannot join.
2. Open **Crew channels > Join**. Administrators and planners can choose **Manage** to create or remove channels. Under **Assign crew**, choose a person, clear **All current and future channels**, select their channels and choose **Save assignment**. An account without a specific assignment follows all channels on its booking.
3. Select **Join voice**. Use a headset. Check **Listen** for the departments you want to hear and **Talk** for those you want to address. Select **All** or **None** independently in either column. Anyone can talk and hear simultaneous replies on their assigned channels. Each speaker is heard once even if multiple channels overlap.
4. Select **Enable mic** and grant permission. Choose **Open mic** for hands-free conversation or **Hold to talk** for a short call. Your open mic follows the Talk selections and stays live when you collapse the panel. **Mute mic** stops transmission. **Mute sound** only affects your headphones.
5. **Text** switches between conversations without changing your audio. Each channel keeps its last 100 messages. Removing a channel also removes its messages. **Leave voice** keeps chat open. After a drop, check the recovered listening routes and reopen the mic deliberately. Restart Whisper separately. Planner does not record audio.

## Call or text one person

In the booking, select **Crew channels > Join > Direct** and choose one person under **To**. Both of you need individual keys and at least one shared channel assignment. Choose **Send** to leave a message even if the other person is offline. The server and its backups retain up to 100 messages per pair per booking. Anyone sharing your key can read your messages.

For **Whisper**, both people join voice and keep **Receive Whispers** on. Enable your mic and hold a name in the desk's Whisper panel. On Android open **Beltpack > Whisper** and hold the button beside the recipient. Double-click or double-tap to latch, then press once to mute. Both people keep their usual channel mix. The recipient can Whisper back or continue speaking to their crew. Releasing leaves the sender's mic off.

In **Manage > Assign crew**, **Allow starting Whispers and private calls** controls outgoing private voice. Existing accounts start enabled. Newly paired phones require an explicit grant. Disabling applies immediately and leaves receiving and direct text available.

Choose **Private call** in Direct for a ringing invitation. You leave crew audio when you call. The other person leaves it only if they **Accept**. Both microphones start off. Choose **Enable mic** on each device to talk and listen at the same time. For quiet background cues, enable **Listen to crew at 25%**. Choose **End** and rejoin crew voice manually.

## Check the audience in 6.0.1

Use the guest option for an occupied seating plan, or choose standing attendees for a concert. You can also add a standing crowd under **Build > Scenery and props**. Inspect the view across a row, then move to the back and check the screens and stage. The refreshed figures load when you open a saved show. The planner uses a simpler shared mesh for large audiences.

## Planning and connected teams in 6.0.0

Use [All tools](https://veevee35.github.io/Event-Production-Planner/tools.html) for the menu index and walkthroughs. Back up your local Operations data under **Files & exports**. Copy your rooms, revisions, custom models and media separately. Open and save older designs in this build to include their latest project records.

### Follow a change through the show

1. Open **Show Planner > Change impact**. Choose **Set room reference** and save the room. Change an LED wall, refresh the room in the planner and inspect the direct changes and affected departments. Follow the links to recheck rigging, signal, power and cable routes. Export the review CSV.
2. Save your edits. In **Event calendar**, choose the correct booking and **Refresh gear**. Use **Link saved show** for a first link. Check changes before committing quantities. Updating linked equipment and labor cost lines is optional. Review manual entries separately.
3. Open **Show & crew > Change impact**. Check related shortages, packing, paperwork, calls and costs. Open **Readiness** for findings, recheck files and review affected documents. Issue updated packets and obtain approvals separately. **Record review** sets the new comparison point for this booking. It leaves open findings and issued documents intact.
4. The room and the booking each keep a reference. Changes propagate across modeled dependencies. A flag means someone should review that area. Field conditions, outside suppliers and equipment missing from the plan still need independent checks.

### Engineering and rehearsal

In **Show Planner > Engineering**, review sound and obstacle studies, support reactions, branch voltage and startup demand, proposed cable routes and supporting evidence. Supply measured data, check assumptions and keep external sign-offs. Treat these studies as estimates requiring qualified review. Apply proposed routes explicitly. In **Timeline**, rehearse a fixed lighting cue during a hold on another stack. Check the automatic follows and export a **Sync report**.

### From reservations to closeout

Confirm overlapping requests against stock, including changes from other bookings. Reissue changed crew packets. For offline field work, export the phone guide, import results, export the review CSV and apply selected valid results. Resolve conflicts separately. Under **Financials**, maintain customer and vendor contacts, review approved changes, record invoices, payments and vendor costs, then reconcile the post-show report.

### Optional shared service

Local mode remains available. For a shared SQLite Operations database, extract **ShowServer/PlannerServer.zip** from the installed application. Follow the enclosed README on a dedicated host with Python 3.10 or newer. Run `python server.py init` once, keep the key private and start `python server.py serve` for a local trial. Network access requires trusted HTTPS. Setup installs no running service. Use **Project & sync > Production server** to sign in. Importing a local workspace into an empty server copies the entire Operations database. Test with synthetic bookings first.

Desk users with planner or administrator access can see financial information. Issue individual, show-scoped access for field teams and client review. Review incoming changes, replace outdated material, revoke unused keys and test a separate server backup. The service shares Operations records and issued material. Each design, linked asset and revision folder stays on its host PC. Keep the shared workspace and offline field guide workflows distinct.

## Field and show tools in 5.9.29

Start in **Show Operations**. Select the booking and refresh gear from the saved room before building new paperwork. Booking transfers, holds and dock times use warehouse local time. Print or export fresh copies after changes.

| From | What to do |
|---|---|
| Trucks & field | In **Room transfers**, schedule a single reserved kit through successive rooms with travel time and two leads. Check the handoff slip. Book a bay in **Dock bookings** and include clearance time. Check case dimensions and permitted orientations against **Venue access**. Measure uncertain turns on site. |
| Show & crew | Use **Crew handoff** to review conflicts before moving calls, roles and tasks. Check both packets before sending. Personal travel remains with its original owner. |
| Warehouse | Give tentative **Holds** an owner and expiry. Recheck availability and confirm a queued request explicitly. Use **Cycle counts** to scan blind, review movements and approve corrections. Issue and return **Consumables** separately from rental equipment. |
| Financials | Select **Day rates** for prep, travel, show and dark days. Refresh the estimate after editing rates. Record a loss or repair, evidence reference and amounts recovered in **Claims**. Release repaired units through maintenance. |
| Signal & cabling | Use **Cable looms** for numbered branch cards. In **Printers**, print and measure a 100 mm strip, enter margins, apply the printer and tape profile to the booking and verify a second strip. Check front and rear **Racks** by unit. |
| Signal & cabling | In **Power loss**, verify the dependency list, simulate one outage and restore the view. In **Mix-minus**, remove each guest from their own return. Set **Intercom** permissions and print station cards. Enter measured offsets under **Lip-sync** and log retests separately. These pages model the plan and record measurements. They do not switch power, adjust DSPs or send signals. |

### Place the room and assign guests

In **Show Planner > Floor plan**, choose a datum and scale. Export the HTML and set-out CSV. Use the sheet size shown and print at actual size without margins. Verify the 100 mm line before using offsets. Position dots indicate missing footprint measurements. Dimensions reference object origins.

Export **Seating CSV**, keep Place IDs intact, fill Guest and import it. Use S for a chair or T for a table. Search or select individual places to edit. Save the room. After rebuilding the layout, review the exceptions, select an empty place of the same kind and move the guest. Unmatched or ambiguous seating needs review.

### Rehearse the show

- In **DMX patch**, set universe, Start and the final channel, then **Reserve**. Amber ranges protect venue addresses. Select a reserved range to release it.
- In **Video switcher**, load a PNG or JPEG, open **Content proof** and mark a logo. Reopen after a map change. Select **Timer** for a confidence monitor to run its private countdown or display a prompt. Prompts are temporary and excluded from Program and captures.
- In **Camera control**, store two shots on the same camera. Set the first with **Focus now** and use **Pull focus** for the other. Use **Record move** and keep the take to play it back.
- In **Timeline**, choose **Hold for Go** for a flexible cue on the internal clock. **Play / Go** releases it. Fixed cues keep running. Check for overlaps after a long hold.
- In **Blocking**, select a character and choose **Props**. Create a microphone, tablet or folder once. At the next handoff, select the new character and give them the existing prop, or put it on a set piece. Scrub both ways to check the exchange.

### Recover work

The app checks for unsaved room edits every 45 seconds outside playback, recording and active character control. After an interruption, look for the UTC timestamp in the project browser and select **Recover draft**. Check the recovered copy with show outputs locked. Save under a new name and verify the patch, devices and cues before enabling anything. Edits after the most recent successful checkpoint may be lost. Keep separate backups of projects and Operations.

## Field changes and rehearsal in 5.9.28

In **Event calendar**, select the booking. After a room edit, save the room and use **Refresh gear** to review the new quantities and patch. **Cable paths** can open Network and Cable trace in the calendar. Check the selected booking before editing. Opening those pages does not copy unsaved room changes.

### Release revised crew packets

In **Show & crew > Revision packets**, choose a department and **Issue & export R1**. Share that file from Exports. Record who received it. The next issue lists additions, edits and removals since that department's last successful issue. Print changed labels and replace obsolete tape on both ends. Previewing CSVs and printing labels leave the baseline unchanged. Reissue affected personal packets separately and record their new receipts. Readiness flags pending changes and receipts after the first departmental issue.

### Verify and move a whole case

Add a packed kit or truck case and register its serialized gear. In **Warehouse > Sealed cases**, choose **Verify & seal**, match the tagged units and physically count any bulk lines. At least one tagged unit is required. Print the 76 by 25 mm QR label. Check out the whole case with one scan in the desktop page or a newly exported Field guide. An intact return can be checked in together. Use **Inspect return** on the desktop for exceptions. Break or replace a seal before changing its contents, then replace the label. An old code cannot check out the new pack.

### Plan the network and troubleshoot a feed

In **Trucks & field > Network**, import compatible copper and fiber cables. Check device roles, speeds, port modes and VLAN membership. Enter expected rates for Dante, NDI, Art-Net and sACN. Follow each flow and its alternate, check overloads and export the port list. Paths are modeled from the plan. There is no discovery or configuration of live switches.

Open **Cable trace** or choose **Trace** beside a line check. Scan either end or enter the cable ID. Connect successive segments by recording the verified patch ports, including any converters. Runs that share a device name are not automatically connected. Network paths include the affected ports and any modeled failover. A changed label suspends its old joins. Unlink those joins, verify the new ports and test again.

Log a fault with initials. Check the suggested spare lengths against the connectors, bandwidth, case and warehouse location. Confirm stock in **Assets & returns** and record the checkout there. Enter the replacement tag in the trace notes and mark a pass only after a successful retest. Trace history keeps the most recent 5,000 local trace checks per booking.

### Measure dispatch during rehearsal

Play scheduled cues on **Timeline**, then pause or stop and choose **Sync report**. The printable HTML opens from the project Exports folder. Save the report before starting another run or playing from a new location. Pause and resume retain the measurements. A seek recall and a manual one-shot do not count as scheduled cue attempts.

Review the average and worst offsets by lane. Each scheduled dispatch shows timecode, milliseconds and frames. One frame or more is late. Skips have a reason and are excluded from averages. This measures when Planner finished submitting the cue against its playback clock. Audio may already have compensated for a late start. Verify actual light, sound and image arrival separately at the venue.

## Schedule shows and check stock

Drag the title bar to move the startup window. Use the top-right controls to minimize, maximize, restore or close it. In a restored window, drag an edge or corner to resize. Closing a changed room still prompts you to save.

Open **Event calendar** or **Show inventory** at startup. From an open room use **Build > Event calendar** or **Build > Show inventory and conflicts**. The separate window lets you plan other shows without changing the current room.

1. Choose **New show** or **Link saved show**. Link a saved design to a new booking or an independent booking you already created. Reusing a room for a second event creates another reservation. Review the proposed equipment before saving. For a complete list from an older design, open and save that room in this version and then choose **Refresh gear**.
2. Enter the checkout and return dates in warehouse time. Include prep, load, drive time, strike and check-in. Leave both dates blank to estimate a show without reserving equipment. Updating the reservation leaves individual schedule entries at their original times.
3. In **Inventory > Warehouse**, add products or import stock from CSV. Match the product key across shows. A blank owned count needs verification. Zero means you have none. Outside holds are only for commitments missing from this calendar. Repairs reduce the usable quantity. Confirmed cross-rentals cover just the selected show.
4. Edit **Total required** on a product to change its reservation. This changes the pull list only. It leaves the room and its embedded inventory alone. A design refresh preserves the shared warehouse and manual quantities, even an explicit zero. Choose **Use saved quantities** to follow the design again.
5. Open **All conflicts**. If one show takes four radios through noon and another takes three starting at 10 AM, six usable radios leave a two-hour shortage of one. Record a confirmed rental or adjust the actual work and reservation windows. A return at the exact time of checkout frees those units.
6. In **Calendar**, select **Schedule template** to build around a show date or shift an existing show's schedule to new dates. Review the rows before adding them. Edit entries for crew calls, meals, rehearsal, show times and cuts. Use **Cover work dates** to include work outside the current hold.
7. Set **Calendar > Time zones** before entering travel. The shared warehouse clock anchors reservations. Set a venue clock per show. Enter flight endpoints with IATA airport codes and choose **Airport local time at each end**. Map an unfamiliar airport in Time zones. Check dates across midnight. During a fall clock change the first occurrence of a repeated hour is used. Review existing times if changing the warehouse clock.
8. Use the same crew names and vehicle IDs on truck runs, rentals and assignments. Separate names with commas. A single-time call marks a moment. Enter a duration to check the whole shift. **Export CSV** follows the schedule filters. **Export ICS** includes the selected show with timed entries in UTC for local display and all-day entries as dates. Exports are snapshots. Planner does not book travel or contact crew.

Wait for **Saved locally** before quitting. Shared stock and schedules are local to this Windows account, under **TSAV Projects / Operations / Schedule.json** with a previous copy ending in **.bak**. Use **Files & exports** to make or restore an independent backup. Export files appear in **TSAV Projects / Exports**. A backup contains all shows, so share only the intended schedule or pull list with the crew.

If the schedule fails to open, use **Recover schedule**. Review the number of shows and products before restoring the previous copy or choosing an exported backup. Recovery saves any damaged file as **Schedule-before-recovery-…json** in Operations. When returning to the calendar, an idle window checks for newer saved changes. If you have conflicting unsaved edits, **Export working copy** before **Reload saved copy** and reapply the changes you need.

For warehouse CSV imports, use a product key or unique stock code for similar items. **Owned** takes precedence over the show quantity. Blank counts preserve existing stock and leave new products unverified. To clear a count, enter zero. Review **All conflicts** after importing.

A truck run that overlaps part of a rental for the same vehicle on that show flags the uncovered time. Check runs with no matching rental separately. The planner also allows company vehicles.

## Run a show from prep through return

Select the booking in **Show operations**. Save design changes in the room before **Refresh gear**. For cases, cable endpoints and design tasks, start with a linked show. Back up Operations separately using **Files & exports**.

1. In **Assets & returns**, register barcodes against units already counted in Owned. Track serial, condition and location individually. Use a keyboard-style scanner or type the code. Avoid counting a tagged repair again in the bulk repair count.
2. Open **Cross-rentals** from a shortage. Export requests, enter vendor quotes with fees, compare totals and confirm the chosen offer with its pickup and return times. The manual **Cross-rent booked** count is for additional bookings. Confirmed orders already count toward this show's demand.
3. In **Crew**, match names to schedule entries and tasks. Record invitations, availability and responses. Inspect the individual travel, ride, call, assignment, meal and cut schedule. Issue a personal packet, share the files directly and record acknowledgment. Reissue when the person's schedule changes.
4. In **Budget**, sync gear and people. Enter unit rates, regular and overtime hours, multiplier, travel, room nights and per diem. Check zero rates, confirmed rental costs and client revenue before exporting CSV. Gross margin is gross profit divided by revenue. Refresh imported quantities after booking changes.
5. Enter each departure as a truck run. Use **Truck runs** to set the vehicle and direction, assign cases and review each diagram and manifest. Check dimensions, payload and loading order. A case can travel once in each direction. Verify the plan against the actual vehicle and load.
6. In **Cable labels**, choose the stock size. Print the HTML at actual size (100%), with the matching page size, no driver scaling, margins or browser headers. Measure a test pair before printing the batch. Attach A and B at the indicated ends and use the codes for line checks.
7. Review **Readiness** before dispatch. Resolve shortages, schedule overlaps, task dependencies, patch issues and missing media. Save edits and refresh the linked design. Recheck files and physically test live signals.
8. In **Field guide**, export the self-contained HTML. Transfer it privately to a phone and open in a browser that runs scripts in local files. Search the schedule, cases or cables, record checks and complete tasks. Enter initials and choose **Save results** before closing. Transfer the JSON back and review it in Field guide. Changes apply only after approval. Re-export after changes and reconcile stale results before repeating checks.
9. Scan gear back into **Assets & returns**, review missing items and record damage. Mark repaired units ready only after inspection. Close each vendor return separately.

**Revisions** compares saved room objects and settings. Each project retains up to 20 earlier saves in its adjacent Revisions folder, in addition to the normal backup. Restore to a separate room file, then open and inspect it before linking a booking. Copy the project, its external media, the revision folder and the Operations backup when moving computers. The room history does not restore the warehouse database or external media.

### Team operations in 5.9.27

Use the department tabs across the top of Show operations. The first row selects a department. The second row opens its tools.

- **Project & sync > Team sync**. The first operator chooses **Create shared copy** on a restricted Windows or SMB file share. This copies all bookings, contacts, rates and warehouse records to a new .planner-team file. Everyone else chooses **Join workspace** and selects that same file. All participants need write access to the folder and the same Planner version. Cloud sync folders do not provide the required locking. Each participant can edit the whole operations database. Opening another room does not change the workspace.
- While connected, Planner checks for changes at an interval that adapts to voice traffic and network settings and waits for open forms. Separate edits merge on save. If two changes conflict, export your working copy and use **Resolve fields** to choose the intended values. Review inventory limits separately. A failed write stays pending until you retry or explicitly reload. Use **Files & exports** for backups. To leave, choose **Return to local**. Rejoin after restarting. 3D projects, room revisions and exports stay on the originating computer.
- **Show & crew > Crew messages**. Add one email address per person in Crew. Configure a STARTTLS SMTP server and sender in **Mail settings**. The Windows helper uses SMTP relay or username and app password authentication. Cloud accounts that require OAuth need a compatible relay. Settings stay in memory until cleared, switched to another workspace or the application exits. Preview messages and attachments before sending. A sent record means the mail server accepted it. Record replies and acknowledgments in Crew.
- **Automate messages** requires separate approval for the displayed show and recipients. While the session is active, Planner prepares invitations, schedule changes and one receipt reminder after 24 hours. The instructions must stay unchanged for a minute. Changes saved by other operators count. The app skips new or renamed contacts and changed addresses. Stop automation before a large reschedule. Check delivery history before retrying an uncertain delivery.
- **Warehouse > Kits**. Build a reusable bill of materials or start from a pull. Include the case, fixtures, cable, hardware and spares. Add it to a show and optionally create a packed case for each kit. Use **Maintenance** to open repair tickets, assign a technician, track parts, schedule the next inspection and release an inspected unit with signoff.
- **Warehouse > Purchase orders**. Confirm a cross-rental quote, create an order, export it for the vendor and log accepted and refused quantities. Partial receipts leave the remaining balance open. Complete pickup and return on the same rental.
- **Trucks & field > Truck runs**. Use **Axles & balance** to enter measured empty axle weights, actual ratings and support positions from the bulkhead. Enter a negative position in front of it. Set case stacking rules and unload order. Check the distribution diagram at departure and after each delivery. These are static estimates for a rigid vehicle with two supports, assuming uniform case contents. Verify loads on scales. Use **Picking** to set bins, follow alternating aisle directions by truck and record partial picks. Checkout is a separate scan.
- **Trucks & field > Field guide**. Export and print equipment labels for eligible stock on the selected pull. Open the guide in a browser that supports local scripts. Use **Scan QR** or **Use photo** for a unit or cable end. Confirm the movement or test before saving. QR decoding stays on the device. Transfer the results file to the planner for review. Export a fresh guide between checkout and return.
- **Financials > Proposals**. Set branding, client details, expiration, pricing tiers and terms. Add packages from gear or kits, offer options and transfer the selected selling price to Budget. Export printable HTML. In **Change orders**, record the client's request and review schedule, cost and gear effects before approving. Approvals adjust reservations and the selected appointment. Handle room changes and staff scheduling separately.
- **Financials > Timecards**. Clock in and out in venue time, record breaks and set overtime terms per shift. **Post-show** compares the original estimate, approved plan and actuals. Enter final revenue and nonlabor invoices. Review paid hours, service parts, damage and open issues. The first approval or actuals entry freezes the original estimate.

## Production tools in 5.9.23

### Issue crew paperwork and paired labels

Give every department the same revision of the show. Use a spare example project to rehearse a last-minute patch change.

1. **Prepare the pull**  In **Show planner > Cable paths**, finish the routes and port names. In **Truck pack**, pack the selected stock, add case destinations and assign unload waves. Resolve cases blocking earlier drops.
2. **Schedule the crew**  Open **Build > Crew packets and labels > Calls & tasks**. Add department leads and calls. Assign checks to the crew and set prerequisite tasks, such as testing power before running a wall.
3. **Issue the plan**  Review **Patch & labels** in rack and stage order. Check the physical cable IDs, any parent bundle IDs and packed case references. Resolve warnings and choose **Issue**. Add a note and save the event.
4. **Print a department copy**  Select the issued revision and team in **Paperwork**. Use **View sheet** for a proof, **Export crew set** for separate department files or **Export packet** for the selected team. You can also choose labels, line checks, calls, manifest or case cards separately. Open the exported HTML in a browser to print or save as PDF. Verify the scale with one label pair.
5. **Check cases offline**  In **Cases & scans**, choose a checkpoint and team. Scan the card with a keyboard-style QR reader or type the case ID and press Enter. Check missing and duplicate cases at prep, truck loading, arrival and return. Export the scan log as CSV.
6. **Change a patch**  Choose **Return to draft**, edit the port in Cable paths, then open **Changes**. Issue the revised plan. Use **Export changes & replacement pairs** and collect retired labels. Save the event again.

Match the run ID on both ends to the patch sheet. Confirm the prior revision still shows the original port.

### Check sightlines, clearances and loads

Open Build > Design checks after laying out the room. Use a copy of your event to compare alternatives.

1. **Look from each seat**  In **Sightlines**, select a target or enter a point. Set eye height above the seating surface. Review the colored seats and the listed blockers. With an imported venue, choose **Include venue mesh** to trace the model. Export seat results to CSV.
2. **Try a trim change**  In **Clearance sweep**, choose the moving object, axis, start and end offsets and extra space. Scrub the motion or use **First contact**. Check the contact intervals before editing the room. This tests translation of approximate equipment envelopes.
3. **Hand off an LED processor**  Apply the wall routing in **Cable paths**. In **Processor packet**, verify the raster, crops, port loads and first cabinet on each output. Set the issue number. Choose **Export packet + test pattern** and **Cabinet CSV**.
4. **Prepare a delay worksheet**  Choose a **Reference** and a **Listener mark** in **Delay alignment**. Enter the listener position and ear height, speed of sound and device latency. Compare arrival times and export the worksheet for field measurement.
5. **Compare equipment profiles**  In **What-if loads**, select a stock profile and enter the replacement ratings. Choose **Compare loads**. Review phase, circuit, PA and rigging differences before confirming **Apply planning ratings**. This edits planning data for matching product keys and leaves the 3D geometry in place.

Confirm the original plan remains unchanged when you leave a comparison without applying it. Use site measurements and qualified review for equipment and rigging decisions.

### Run two cameras and rehearse a backup

Use two local XInput controllers on the same Windows machine. An operator can also run the camera desk alone.

1. **Check the camera bank**  Open **Video > Camera control > Readiness**. Review each camera number and resolve missing, locked or disabled feeds. Reconnect a feed or use **Locate** to find it in the room.
2. **Save a shot**  In **Shot presets** name the framing and choose **Store shot**. Change the lens and aim. Recall with **Cut** or a timed **Move**. Put the camera off Program before recalling.
3. **Assign the second operator**  Stop playback. In **Operators**, assign B cameras, choose distinct controller slots and enable two operators. Select **Control camera** and center both controllers. The D-pad cycles each assigned bank.
4. **Transfer a camera**  Request the camera for A or B. The current operator accepts with gamepad A or declines with gamepad B. Use **Record both** and **Keep both** to put both moves on the timeline.
5. **Budget background views**  In **Multiview** adjust resolution and frame rate for background tiles. Watch the frame time and LOW badges while switching Program, Preview or control. The priority feeds keep the normal capture path.
6. **Rehearse failover**  With external output locked, open **Video switcher > Backup drill** and pair the current Program feed with a standby. **Simulate loss** masks the local monitor and cues the real Preview bus. Verify Preview before using **CUT**, which changes Program. End the drill.

Review the two camera rows on the timeline. Verify the backup appears on Preview before you confirm the cut.

### Rehearse privately and compare takes

Keep the rig offline while testing virtual cues, alternate movement and new stage marks.

1. **Lock outputs first**  Open **Outputs > Lock all show outputs**. Verify **PRIVATE** on the top bar. This stops MIDI out, direct Art-Net, DMX ports, VISCA and NDI Program. Local sound and inputs remain available. The lock applies for this application session. It does not stop physical motion or guarantee a receiver blackout.
2. **Find an editor**  Press `Ctrl+K` in the viewer or choose **Find**. Search for pixel map, focus or a department. Follow the menu path or choose **Open**. A missing prerequisite appears on the result.
3. **Bind a lighting position**  Save a fixture group. Select the lectern in 3D and open **Lighting > Focus positions**. Name the mark, choose **Link to selection**, adjust height, select the groups and save. A fixed mark can use world coordinates without a link.
4. **Check aim before committing**  Move the lectern, reopen its mark and choose **Preview aim**. Review the old and proposed target, included heads and skips. Choose **Approve aim for listed fixtures** only when the list is correct.
5. **Save alternate takes**  Keep a camera move or walk in Blocking. Name the active take in the movement inspector. Record another pass. The previous track, including sections outside the punch, becomes an alternate. Compare finish times and choose **Use** at a cue to see the difference. Save the show.
6. **Review one protocol at a time**  Choose **PRIVATE > Review** on the needed protocol. Confirm the destination and allow only that output. VISCA commands may resume immediately. Restart stopped senders in their respective tools. The top bar shows **PARTIAL LOCK** while some protocols remain locked.

Reopen the show and confirm the named take and linked mark are still available. Recheck output permissions after restarting the application.

## Set up the workspace

Choose **Settings** on the top bar or **File > Settings**. The controls in this guide use the default assignments.

| Tab | What to change |
| --- | --- |
| **Project** | Set the show name and working units. Choose whether the builder opens at startup. Use **Edit show** to revisit the current layout and equipment. |
| **Graphics** | Choose a quality level, frame limit, VSync and render scale. If the room feels slow, try a lower scale and compare the same view. |
| **3D viewer** | Set the field of view, flight speed, mouse sensitivity, zoom speed and vertical look direction for the room. |
| **Blocking** | Adjust walking speed and Free cam speed separately. Tune the mouse and right stick or invert vertical look. |
| **Camera control** | Select a controller, adjust the stick dead zone and set pan, tilt, zoom, iris and focus speed. Swap the left-stick axes, invert tilt or reverse focus direction. |
| **Keybinds** | Switch between **3D viewer & editing** and **Blocking**. Change room navigation and editing shortcuts, or assign keyboard keys and gamepad buttons for Blocking. |
| **Show control** | Set the timeline frame rate, select MIDI input and output ports and follow the links to the output controls. |

For example, under **Keybinds > Blocking**, find **Camera / performer** in the **Controller** column. Choose a D-pad button if you prefer it to clicking the left stick. Choosing a button already in use swaps the two actions. Apply the changes, then enter Blocking and check the hints along the bottom.

![Settings for the show, viewer, controls and playback](Guide/Settings.png)

## Choose external video inputs

Open **Video switcher > External sources**. Search for an NDI sender on the network or a local Spout sender sharing a Windows DirectX texture. Choose **+ Add** for each feed you need. Confirm the picture on **PVW** before taking it live. The switcher remembers chosen senders with the show. To drop one, route every bus using it to another input, then choose **Remove**.

## Map an LED wall

Open **Pixel map + ports** for one screen at a time. In event setup, use **Video** beside **Left LED** or **Right LED**. For the center screen, open **LED backdrop**, enable **Include in event** and use the same button. In the full LED editor, look under **Processor canvas**.

1. Match the canvas resolution to the input. For example, a wall with eight columns and five rows of 128 × 128 cabinets uses 1024 × 640 pixels. To split one UHD feed across two such walls, use 3840 × 2160 for both canvases. Select all cabinets and set X 0, Y 0 on the left wall. Apply, then open the right wall and set X 1024, Y 0.
2. In **Select / move**, drag from empty space or an unselected panel to box several cabinets in either view. Release, then drag a selected panel on the processor canvas. The group keeps its spacing and wiring. The physical wall stays in place. Ctrl toggles individual cabinets and Shift selects a range.
3. Turn snapping off for fine moves or enter X and Y in pixels from the upper left. Overlapping cabinets repeat source pixels. Pick covered panels in the wall view. Keep every active cabinet inside the input before applying.
4. Choose **Port mapping**, select an output and drag through cabinets in cable order in either view. Check the sequence numbers at each turn. Blank panels do not use a position. Right-drag to release panels to automatic routing. Automatic routing skips ports that already have a manually drawn chain. Row and column snakes replace all paths. Power runs are independent.
5. Check the pixel load and split long chains across ports if necessary. **Undo** reverses a change. **Cancel** discards this editing session. Choose **Apply** to keep both the pixel layout and data wiring. In the full editor, finish with **Create wall**, **Update wall** or **Use backdrop** as appropriate.
6. Save the show. Check processor and port loads under **Show planner > Cable paths > LED walls**. Preview and regenerate existing cable runs after wiring changes. Check the LED port map under **Video switcher > Screens > Test patterns**. The map simulates the plan. Configure the hardware separately.

[View the combined cabinet layout and port map](Guide/PortMap.png).

## Arrange a camera Multiview

Open **Video > Multiview** or choose **Multiview** in the switcher. Drag its tab to a second monitor to keep every camera feed visible. Red **PGM** and green **PVW** identify Program and Preview. Drag one tile onto another to swap positions. **Reset layout** restores input order. Save the show to keep your layout.

When you reopen a saved show, all saved camera inputs reconnect, including cameras off Program, Preview and Aux. You can pick a new angle without first putting it on a bus. On older versions, choose **Video switcher > Refresh inputs** if a camera is missing.

Open **Video > Camera control**, select the camera and choose **Control camera**. Click an available feed in that switcher's Multiview to control it immediately, even in a detached window. The **CTRL** badge follows your selection. Program and Preview keep their assigned sources. Moving a camera marked **PGM** changes the live shot.

With either page active, press **D-pad Up** for the next camera or **D-pad Down** for the previous one. Each press follows the tile order, skips locked or unavailable cameras and wraps at either end. During a take, control stays with the recording camera until you choose **Keep move** or **Cancel**.

![Multiview camera page](Guide/Multiview.png)

## Check motion on a room screen

During a private rehearsal, route a camera to a screen in **Video switcher**. Choose that camera on the **Camera control** page and pan across the stage. **Balanced** reduces trails on video while smoothing the room over several frames. For fast action, open **Settings > Graphics > Screen motion**, choose **Sharp video** and click **Apply & close**. The 3D view uses only the current frame. Fine edges on truss and railings may shimmer. Return to **Balanced** to smooth those edges.

This preference stays on this PC. Both modes keep your camera focus, iris and timeline moves. If the switcher image is still soft when the camera stops moving, check focus. Close Multiview when you no longer need to monitor every angle to reduce GPU load.

## Record a camera move

1. In **Timeline**, pause and click the ruler where the move should start. Turn off timecode chase and leave Blocking. During rehearsal, disarm any outputs you don't intend to trigger. Recording runs the rest of the show, including armed cues.
2. Open **Video > Camera control** or click **Camera control** from the switcher or Multiview. Drag its tab to a second monitor to keep controlling a shot while switching inputs with the mouse. Choose an unlocked virtual camera from the list and click **Control camera**. The private monitor follows it without changing any bus. Check for **ON AIR** before moving a Program camera.
3. Frame the starting shot. Pan and tilt with the right stick. Push the left stick up to zoom in, down to zoom out, left to open the iris or right to close it. Use LT for nearer focus and RT for farther focus. Click the right stick (R3) to toggle continuous autofocus on the center of the shot. Either trigger returns to manual focus. The timeline records the resulting focus distances. Use Frame stage to recover a wide shot. Choose Auto or a specific XInput number and center both sticks after connecting.
4. Move one control, then tap **LB** to slow it down or **RB** to speed it up. The highlighted slider and the Multiview header show which control will change. Four taps halve or double its speed. Hold a bumper on an XInput controller for a larger change. You can also drag any sensitivity slider from 0.01% to 300%. The logarithmic scale allows smaller changes at the slow end.
5. Select **Record move**, perform the move, then choose **Keep move**. **Cancel** discards the active take and restores the starting shot. Choose **Keep move** in Camera control or Multiview before switching pages. Leaving both pages keeps your take and pauses the controller. Choose **End control** when you finish.
6. Open **Timeline > Characters + cameras**. Select the camera row and choose **Play from start**. Drag a take or edit **Track start** to shift the whole row. Recording over an existing take replaces only the recorded interval. Save the event to keep the tracks.

If movement stops, check the XInput number in **Camera control**. With **Auto** selected, center the sticks and release both triggers after reconnecting. Choose a specific slot to ignore other controllers. If the receiver stays unresponsive, power cycle the controller. Raise **Stick dead zone** under **Settings > Camera control** for a stick that drifts near the center.

**R3** toggles autofocus in **Camera control** and Free cam in Blocking. Autofocus holds its last distance when the center is empty. The camera samples visible surfaces around the center of the feed. Use the triggers to focus through foreground objects.

Camera tracks operate the simulated cameras locally. Use separate Video cues for switcher cuts. Recorded movement sends no VISCA commands.

![Camera control page with live monitor and sensitivity sliders](Guide/CameraControl.png)

![Two independent camera tracks on the show timeline](Guide/CameraMoves.png)

## Record a performer's blocking

Open **Timeline** and pause the show. Choose **+ Character** and type a role or name in **Character name**. A performer appears near the center of the main stage, or on the floor in an empty room. Each character gets an independent color and row. Choose **Characters + cameras** to see the whole cast. The arrows beside the cast range show additional rows.

Click the ruler to set your start time, select a character and choose **Enter Blocking**. The 3D view follows that performer. Rehearse the starting position, then start recording. Audio, lighting, video, other performers and armed MIDI cues run from the playhead. Disarm external outputs for an offline rehearsal.

| Action | Keyboard and mouse | Gamepad |
| --- | --- | --- |
| Enter Free cam or return to Follow | F | Click the right stick (R3) |
| Lock the camera and control the performer, or release the lock | C | Click the left stick (L3) |
| Walk in Follow or Locked cam, fly in Free cam | W, A, S, D | Left stick |
| Turn the performer or aim the free camera | Mouse | Right stick |
| Lower or raise the free camera | Q / E | LB / RB |
| Walk or fly faster | Hold Shift | Right trigger |
| Start recording or keep a take | R | A |
| Discard the current take | Backspace | X |
| Rewind to the take start while stopped | Home | Y |
| Keep any recording and return | Esc | B |

Only recorded movement is saved. A new take replaces the time you recorded on the selected row. A character holds the last mark between takes. Drag a take or edit **Track start** to shift that character's entire row. Use **Go to start** and **Preview in 3D** to check timing. Choose another character to record the next part. Save the event to keep the cast, names and movement.

![The follow view while recording a character](Guide/Blocking.png)

### Record from a fixed angle

1. In **Follow**, walk the performer to the starting mark. Press **F** or click **R3**. In **Free cam / Camera control**, the performer holds position while you fly to the audience and aim at the stage.
2. Press **C** or click **L3**. Check for **Locked cam / Character control**. The view stays fixed. Press **R** or gamepad **A** and walk the performer toward the lectern. Forward follows the direction the performer faces.
3. Press **C** or click **L3** again to reframe the shot. From either view, **F** or **R3** returns to **Follow**. Switching views during a take keeps the clock running. The timeline records the performer's movement only.

![Free cam with the performer holding position](Guide/FreeCamera.png)

![Locked cam with the performer walking through the fixed shot](Guide/FreeCameraLocked.png)

For an 8BitDo Ultimate 2C Wireless, select 2.4G, plug in the USB receiver and turn the controller on. Wait for a steady light. Activate the 3D view. The top bar shows the active XInput slot. If **No XInput** persists, check the pad in Windows Game Controllers (joy.cpl) and reconnect. The view checks for newly connected pads automatically.

## Sync sound, lighting, video and MIDI

1. Save your lighting scenes and add the switcher inputs. Open **Timeline**, choose a frame rate and click the ruler or enter a time in **Go to time**. Enter seconds, minutes and seconds, or `HH:MM:SS:FF`. The 29.97 setting uses drop-frame numbering.
2. Click **+ Audio file** to link a local recording. Windows Media Foundation reads the audio track of a MOV or MP4 file. MP3 and WAV work too. Other formats depend on the codecs installed on this PC. Use a PCM WAV if a source will not decode. To replace a missing file, click its name in **Cue details**. Keep a copy with the event when moving to a different PC.
3. Add **+ Light scene** and **+ Video** cues where you want the changes. Select a switcher input for Program, Preview or an Aux bus. A Cut takes the current Preview. Auto uses the switcher's existing Auto action. Lighting uses each scene's delay and fade. Exit Blind before running lighting cues. Any lighting cue crossed while Blind is holding the output is skipped.
4. Click **Play**. Pause to drag cues or set exact start times. Use **Cue list** to select overlapping events. A jump recalls the latest saved scenes and routes and seeks the audio. It skips earlier MIDI triggers. **Stop** returns to zero. Closing the timeline window leaves the transport and armed devices running.
5. In **MIDI setup**, choose an input and **Arm input**. Use **Learn** beside a transport action or the selected cue, then press the desired pad. A control change triggers once until it returns to zero. MIDI Start restarts at zero, Stop pauses and Continue resumes. Choose **Chase MIDI timecode** to follow 24, 25, 29.97 drop or 30 fps. Match the display rate to the sender. A full-frame message locates, forward quarter frames run the show, and timecode loss holds playback. The local clock also offers 60 fps.
6. To trigger Resolume or Companion, select a separate physical or virtual MIDI output. Configure that port as an input in the receiving application and map a test action there. Add **+ MIDI** at the desired frame and match the channel (1–16) and Note, Control change or Program change number (0–127). Notes send a release after the gate time. Arm the output and rehearse on a test target. Use different port names for input and output to avoid feedback.

Save the event to keep the timeline, device choices and assignments. Every load starts stopped with both ports disarmed. Verify the actual media and MIDI connections before a show.

![Timeline with a count-in, three lighting scenes, camera changes and graphics triggers](Guide/Timeline.png)

## Edit lights in Blind

1. Choose **Light console > Blind edit**. The amber indicator shows which scene is held on the selected stack. All stacks hold their live frame, including effects and follow timers. The viewer keeps showing your adjustments. You can close the console and come back without sending the preview to the stage.
2. Open **Scenes**. Use **GO** to preview another scene or adjust the lights in the viewer. Choose **+ Capture current look** for a new scene. To update one, choose **Edit** on its row, check the delay and fade, then click **Replace with current look**. Enable **Capture house lights** to include the house grid.
3. Choose **Exit Blind**. The original output resumes. Each updated live scene plays from the held look with its saved timing. Other scenes stay stored for later. Preview adjustments you did not capture are discarded. Save the event to keep your scenes.

For example, hold a scene at 30%, preview 90%, replace the scene with a two-second fade and exit. The stage starts at 30%, reaches 60% after one second and finishes at 90%. A start delay runs before that fade.

**Blackout** and **Stop sending** still affect the real output. You can start a new Art-Net session only outside Blind. Changing the patch stops the existing stream. Blind holds the lighting controls only. It does not hide the viewer from anyone who can see your screen.

## Edit a show

Choose **Edit show** in the main view or **Build > Edit show in builder**. Review the room and equipment, switch between Quick and Advanced as needed, then choose **Update show**. **Cancel** leaves the layout alone. **Undo** reverses the update in one step. Use **File > Save as** to keep separate versions or change the name. **New event** starts another project.

New shows save their builder settings with the project. For earlier files, the builder estimates settings from the objects it recognizes. Review that preview before applying, especially if you renamed or removed generated pieces. A hand-built scene with no recognizable layout keeps its objects and adds the requested layout alongside them.

In windowed mode, drag the app title to move the main view between monitors. Drag an edge or corner to resize it. The restored window can be taller or wider to match the available space. The three buttons at the top right minimize, maximize or restore, and close this window. Closing a modified show offers to save it first. **Present** hides the title bar. Press **Esc** or choose **Return to design** to bring it back.

### Calculate in numeric fields

Use the field's displayed units. Replace the contents with a calculation and commit it the same way as a number. Multiplication and division come before addition and subtraction. Parentheses change the order.

| Enter | Result with a starting value of 24 |
| --- | --- |
| `(8 + 4) * 3` | 36 |
| `+=2` or `+2` | 26 |
| `-=2` | 22 |
| `*=1.5` or `*1.5` | 36 |
| `/=2` or `/2` | 12 |
| `-2` | Negative two, where permitted |

For a relative change, the app evaluates the entire expression after the operator first. For example, `*=(2+1)` triples the starting value. Whole-number fields such as camera counts require a whole result. Fix incomplete expressions and division by zero before applying. Existing field limits still apply.

## Tune and share a light

1. Select one or more DMX lights in the 3D view or **Light console**. A mixed slider rests in the middle. Dragging by +15 percentage points moves 30%, 50% and 95% to 45%, 65% and 100%. Reverse the drag to recover the original spacing. Use a numeric field or a color swatch for an absolute setting. Each drag is one undo step.
2. Aim a spot at a light surface and open **SVG gobos and color tuning**. In the fixture chart, find the primary gobo wheel's DMX values for a static slot. Enter the inclusive **Start** and **End** bytes (0–255), then choose **Import SVG gobo**. A single byte is valid. Reusing the same range replaces its image. Partial overlaps are rejected. The imported image is selected at the midpoint. Use the arrows to browse saved slots, **Use slot** to recall a range and **Remove slot** to return it to stock.
3. Use plain vector art up to 1 MB. Solid silhouettes on transparency let light through. For mixed black and white artwork, white passes light and black blocks it. Outline text and expand images, gradients, effects, clip paths and masks into simple filled paths first. The renderer fits the drawing to a 2048 × 2048 mask and filters down to the screen size. Focus, frost, rotation and framing still apply.
4. A custom slot sends its mapped byte on a compatible primary gobo channel. Unmapped positions keep the catalog's limited output range. An unpatched wheel only changes the preview. Check the actual fixture mode, wheel and installed pattern with Art-Net stopped. The SVG represents the physical glass or metal pattern. It cannot install artwork on a fixture.
5. Set **Preview RGB gain** to match the white balance of the real unit. These gains affect the simulated beam. The console color controls still determine the DMX mix. Save the show to embed the artwork and settings.
6. Choose **Export custom fixtures** to save the selected DMX lights in one `.eppfixtures` file. It contains catalog IDs and modes, the gobo wheel, current color recipe, color wheel, RGB gains, focus, gobo position, rotation and spin. Your show, location, DMX address and local paths stay out of the file. The limit is 512 fixtures or 16 MB. Each light holds up to 64 SVG slots and 2 MB of SVG text.
7. On the other computer, open **Choose a light > Import custom fixtures**. The matching entries appear under **Custom** for this session. Choose a row to place it at the next free address. Save the show to keep the placed lights. Use the same catalog version on both computers. Third-party models and GDTF source files are not bundled.

## Try the lighting and audio tools

- In **Advanced start > Lighting**, search by fixture name, manufacturer or mode in the front, upstage and perimeter selectors. All three have 1,706 light profiles.
- Open **Quick tools > Light console**. Click a fixture to toggle it. **Ctrl-click** a fixture to select only that light, even if it was already selected. **Shift-click** another row to select the range from your last pick. Click and Shift-click also select a range in the group list. Fixture ranges follow the filtered list in the direction you clicked. Overlapping groups include each light once. Search by name or patch and use **Select shown** to replace the selection or **+ Add shown** to expand it. **Downstage**, **Upstage** and **Uplights** select fixtures with the corresponding builder names. Hidden and locked fixtures are skipped.
- **Patch** opens the 512-channel universe map. Select an existing DMX fixture to move its address, or pick a new profile and choose a free range. Use **Lighting** on the patch or console tab to open the lighting tools.
- Keep a gobo aimed at a fixed wall and move the viewer back 500 ft (152.4 m) from the projected pattern. Check the pattern on the surface. The fixture’s throw is independent of viewing distance.
- Enter a group name and choose **Save new**. Recall a group by name, combine groups with **+**, then use the sliders, percentage fields or color swatches. **Mixed** means the lights have different values for that attribute. **Update** replaces the active group's membership and name. Save the event to keep groups.
- Choose **Aim in 3D** in the console to aim the fixtures or groups you picked there. Click one target, or choose **Even spread** or **Cross-shoot** and Shift-drag a line. Ctrl-click the aim button to step through the highlighted lights from stage right to stage left. This works in a detached console too.
- Select several fixtures and open **Effects**. Choose an attribute and wave, tap at least twice or type 1 to 2,500 BPM. Choose row, selection or DMX order and a chase direction. **Sync wave** ends the chase. Each step is a beat. High rates can skip steps on the display and on the rig.
- Try [Color flick](Light-Options.html#color-effects) under **Effects** on DMX lights. Pick an accent swatch, adjust **Width** for duration and **Depth** for strength. **Effects > Color** also offers **Double flick**, **Decay**, **Crossfade**, **Steps** and **Shuffle**. Choose **Off** on the Color lane to restore the base color.
- Use **Light show > Scene stacks > + New stack** to assign different fixtures to independent stacks. If assignments overlap, the most recent GO takes the shared lights. **Stop all stacks** ends all sequences.
- Open **Lighting > Art-Net output** only when connecting to a dedicated lighting rig. Follow [the connection guide](Start-Here.html#artnet). Direct output transmits full 512-channel frames to the specified node IPs. Unused slots go to zero. Blackout still sends movement. Stop sending may leave a node holding its last output. Test fixture profiles, motion, shutters and the physical stop before use.


- Choose **Open > Try lighting show** and open **Quick tools > Light show and scenes**. The example has 24 lights and eight scenes. Start **Perimeter > Chase 120 BPM**, then switch to **Stage** for the five stage looks. **Walk on** advances to **Opening remarks** after a 0.5 second fade and an eight second hold.
- Choose **Copy scene** beside a scene to append an independent copy of its saved look, timing, effects and any captured house settings. Copying leaves playback unchanged and works with Edit mode off.
- Before **+ Capture current look**, check **Capture house lights** to save the master, blackout, grid, zone settings and whether auto house lights are on. The checkbox starts off for each new scene. **Scene + house** recalls the house after the start delay and fades levels and color temperatures with the scene.
- Use **Edit mode > Edit > Replace with current look** to update a scene. Check **Capture house lights** to record the current house settings or clear it to remove them from that scene. **Save name and timing** preserves the saved look and house settings. See [the scene guide](Scene-Stack.html).
- In **Quick start** or **Advanced start**, choose **Lighting > Room perimeter uplights**. Set the total, model and color. The console starts each perimeter light at **50 pan** and **45 tilt**. At **pan 50**, **tilt 50** points straight up and **tilt 45** tips all beams 9 degrees toward their own wall or drape. Select **Uplights** in the light console and choose **Up 50** or **Wall 45** to change the whole perimeter together. The same values work with fixed PARs and moving heads. Each base sits flat on the floor with its center **1 ft (30.48 cm)** from its wall. The beam washes up that wall. Where drape covers the wall, the planner measures from the fabric and keeps lights clear of the foot plates. A center LED backdrop leaves the wash on the exposed sides. Check corners and doors on imported venues.
- Drag a fixture in the preview or open **Edit uplight map** for a numbered, zoomable plan. The light faces the closest wall or drape and snaps to the same 1 ft setback. Hold **Shift** to drag freely or use the arrow keys to nudge. Gold outlines mark manual placements. Right-click a light to reset it. **Apply** keeps the map and **Cancel** rolls back this round of edits.
- The room, stage and drape can change while you plan. If an edited position becomes unavailable, that light uses automatic spacing until the position is clear again. **Reset all positions** clears saved overrides. The built event uses the displayed placements for aiming and pre-run cables.
- Choose **Show planner > PA coverage**. Draw the audience, set ear height, select a stack and click a far target. Set the near range and click **Aim at target**. Review each cabinet in the side view before **Apply to room**. **Aim CSV** exports the grille positions and axis intersections. The calculation uses a flat listening plane and editable geometric angles. Confirm real acoustic behavior and hardware in the manufacturer's tools.

### Set house lights by zone

For a quick change, open **Light console > Fixtures & groups** and select **House lights** below the fixture shortcuts. The master scales the whole grid while preserving the mix. Use the all-zone level to set the same level everywhere. A blackout or a zero master keeps every zone dark.

Open **Quick tools > Light console > House lights** in an indoor venue. **Auto house lights** starts off. Turn it on to replace the general room lighting with downlights on a centered **10 ft × 10 ft (3.048 m)** grid. In an imported room, check the floor and ceiling under **Build > Room surface bounds** first.

1. The map shows the stage at the top. Start with front, middle and rear zones. Change the number of rows and columns to divide the room into as many as eight sections in each direction.
2. Click a zone to rename it. Shift-click to combine zones or choose **Select all**, then set brightness and white temperature together. For a walk-in look, try the front at 15%, the middle at full and the rear at 65%.
3. **House master** scales the entire grid. **House up** and **House dim** set the master to 100% and 8%. **Blackout** keeps the room dark while leaving the show rig and screens running. **Restore** brings back the programmed levels.
4. Save the project to keep the layout and levels. Turning **Auto house lights** off restores the normal room fill. The grid is for preview and stays out of the Art-Net patch and equipment list. The preview supports up to 4,096 downlights.

## Build your first show

1. Double-click **Start-Event-Production-Planner.cmd** in the project folder. For a portable copy, take the entire `Saved/Packages/TSAV59Live/Windows` folder and run **Event Production Planner.exe** inside it.
2. Pick **Conference**, **Concert**, **Worship** or **Banquet**. Enter a name and a guest count from 1 to 20,000. Try Conference with 120 guests to start.
3. Leave dimensions blank to fit the layout automatically. Choose **Feet / lb** or **Metric**. If you have a room drawing, enter its width and depth. Width runs left to right as you face the stage. Depth runs from the audience to the back of the stage. Enter decimal feet, so 24 ft 6 in is 24.5.
4. Choose equipment, open **Drape** or **FOH** for optional staging, then select **Build event**. The diagram is a schematic. Check the actual clearances in **Top** view. To change the setup, use **Undo** and **New event**. Save first if you want to keep the original.
5. Select **Save**, enter a name and save your project. Use **Save as** to make a second version for a different budget or room.

| Event | Layout options |
| --- | --- |
| Conference | Theater, Classroom, Chevron |
| Concert | Standing, Reserved seats, Fan seating |
| Worship | Processional, Angled rows, Fellowship |
| Banquet | Rounds of 8, Cabaret of 6, Family tables |

Select **Outdoor** for a marked open site. Larger audiences use simplified geometry. The guest count is a planning target. Check aisles, sight lines, capacity, clearances and egress with the venue.

### Set units for the whole app

Use **Units** on the room toolbar to switch at any time. The app remembers the choice on this computer across launches and projects. It updates the room, inspector, equipment tools and all Show planner departments. Changing units preserves physical sizes, positions, weights and cable lengths. Finish any open planner dialog in its labeled units.

| Measurement | Feet / lb | Metric |
| --- | --- | --- |
| Room dimensions, positions and cable lengths | ft | m |
| Small dimensions, including panel sizes | in | cm or mm as labeled |
| Equipment and truck weights | lb | kg |
| Cable weight per length | lb/ft | kg/m |

Planner CSV headings identify the exported units. Product names, part numbers and your own labels keep their original text. JSON backups keep their stored units. When importing a model, select the units used by the source file so the app can scale it correctly.

### Place custom seating and furniture

1. In **Advanced start > Room** or **Edit show**, enable **Custom seating** to replace the generated audience with a clear floor. The guest count remains your planning target. The viewer opens the seating tools after the build. To keep existing rows, open **Quick tools > Custom seating** directly in the viewer.
2. In **Auto fill**, choose **Surface** to select one continuous floor or tier of your imported room, **Triangle** for a single mesh face, or **Two corners** to limit the section to a rectangle. For two corners, click opposite points on the same level. Pick from above. A separate balcony or landing gets its own selection. For a packaged mesh without readable vertices, use an OBJ or STL export of the venue.
3. Choose the furniture and set its width, depth, height and facing. Set the horizontal and row spacing from center to center. Use the edge gap to move rows away from the perimeter. Enter the number across and rows per block, then the clear aisle width. Zero disables a block break.
4. Inspect the blue footprints and orange backs. The optional obstacle filter uses the bounds of placed items. Verify entrances, steps, clearances and sightlines yourself. Choose **Apply** to create the section as a group. Repeat on the next surface.
5. For individual items, choose **Place one**. Pick a couch, coffee table, cocktail round or another item, then click the floor at each desired position. **Edit** lets you select a custom item or section and change its size and facing. Choose **Apply**, then **Done**. Use the normal move and rotate tools to reposition the selected object.
6. **Undo** reverses a placement or edit. Save your show to keep sections, individual pieces and dimensions. The inventory includes each placed piece.

[See the custom seating preview](Guide/CustomSeating.png)

### Customize seats and cameras

- In **Room**, enable **Customize seating blocks**. Choose the maximum seats across, the number of rows between cross aisles and the aisle width. Banquet formats count tables across. Check the seating map and guest count before building.
- In **Video**, choose **LED walls** or **Projection screens** for the side displays. Select either side or both. With projection, enter the image size, image bottom and lens distance. Choose **Front** or **Rear** and check the throw triangle on the map. **3D throw guides** shows the light path in the room. The side displays follow Program and the LED backdrop keeps its own output.
- Set **Camera positions** in Quick or Advanced start. Each position is one support. Use up to 12 cameras total, including second heads. For example, six dual PTZ poles give 12 independent switcher inputs.
- With video enabled, drag a blue camera on the preview or open **Video > Camera map & risers**. You can also open the map from **FOH**. The stage is at the top. Select a numbered camera, then drag it to open floor. Its line points to the subject. Scroll to zoom, drag empty space to pan, or use the arrow keys for small moves.
- Check **Camera riser** for the selected camera to add a 4 × 4 ft platform. Set its height from 6 to 48 inches. The default is 24 inches. Enable **Operator deck** for a matching 4 x 4 ft deck behind the riser. This also enables the riser if needed. Pick **Left**, **Rear** or **Right** stairs as you face the stage. Turning off the riser also removes its operator deck. Drag the blue marker to move the complete setup.
- Choose **Tripod** or **PTZ pole** per position. The Schedule 40 pole stands on an 18 inch square baseplate. Choose **Second PTZ camera on this pole** to mount two independent heads side by side. The second cameras are numbered after the primary cameras. Each head has its own SDI, control and power runs. Check the displayed lens height and clearance. Right-click resets the position. **Cancel** discards all map edits and **Apply** keeps them for the build.
- Gold camera pins keep their distance from the stage when the room changes. If a pin turns red, move or reset it before building. A blocked drop keeps the last clear position.
- After building, select the camera riser or operator deck in 3D. Choose **Configure camera riser**, change the height, operator deck or stairs, then choose **Apply changes**. The camera heads and support follow the platform. Older projects use the original mounting locations to identify linked parts.
- When a screen or backdrop uses crank-up towers, choose the F34 truss finish in the support settings.

### Put confidence monitors in front of the stage

1. In Quick or Advanced start, open **Video**. Under **Confidence monitors**, choose one or two displays and a diagonal from 32 to 85 inches. You can leave side screens and the LED backdrop off.
2. Set each feed to **Program**, **Preview**, **Aux 1** or **Aux 2**. If the backdrop already uses an Aux, choosing that Aux mirrors the backdrop.
3. Open **Monitor map**. Drag the gold rectangles between the stage and first row. Arrows nudge the selected display. Shift multiplies the step by ten. Right-click to reset one display. Choose **Apply**. With pre-run cables enabled, each monitor gets SDI and power.
4. After building, open **Video switcher / Inputs** and choose the monitor. **Load notes** displays a PNG or JPEG privately. Keep the original file available when reopening a project. Choose **Direct input** to follow a specific source even during cuts, or select a shared output to follow the switcher again.

[See the confidence monitor map](Guide/ConfidenceMap.png) or [compare Program and Preview from the stage](Guide/ConfidenceView.png).

### Add pipe and drape or raise front of house

New events start without a backdrop. Both **Quick start** and **Advanced start** have **Drape** and **FOH** pages.

- Under **Drape**, turn on **Include in event**. Choose a fabric color, height and maximum bay width. Use **Fit to stage** or enter a width. Ground support places uprights and floor plates at the ends and between bays.
- Choose **Flown** to add a dedicated, auto-fit F34 header. Set the lower edge and scroll down to choose the finish, motor model, pick count, end inset, chain and hardware. Auto spacing keeps the first and last motors within 8 ft of the truss ends and adjacent motors at most 40 ft apart. This is a layout starting point. Check load limits and actual rigging points with your rigger. The header and motors move, save and undo with the drape. Older flown drapes also receive this default header.
- **Show planner > Truss & motors** assigns the cloth, bars and ties to the center of the drape's own run. Enter their weights in Inventory, then review motor settings, rigging, venue limits and support reactions. Bar ties and motor picks have separate counts. With room surfaces set, the chains extend to the chosen ceiling. The planner counts the full chain mass.
- To add a run later, choose **Quick tools > Pipe and drape**. Place it **Behind the stage** or **In front of camera**, then position it in the room. Click the drape to edit it. For an older event, select its backdrop and choose **Replace with pipe and drape**. Reversing that replacement takes two undo steps.
- In **FOH**, choose a desk position as you face the stage. Enable **Raise front of house on a stage** and set width, depth and height. **Skirt all sides** adds the skirt to the parts list. Stage and FOH skirts continue behind stair flights on skirted edges. The desk and chairs rise together. Enter the number of 8 ft tables to place side by side. Camera risers are separate from the FOH platform.
- Under **FOH stairs**, choose **House left**, **House right**, **Both sides**, **Rear** or **None**. A new riser starts with 3 ft wide stairs on house left and handrails. Keep **Auto steps** on to follow the riser height, or turn it off to enter a step count. Check the stair run, landing and access in **Top** view.
- Choose **Quick tools > FOH stage** to add a desk or select an existing desk to edit its riser. Clear the stage option to return the desk to floor level. Review decks, legs, custom pieces and skirting in **Inventory**.

### Stage, truss and LED supports

Choose **Flown** on a side LED wall, the stage backdrop or drape to reveal **Truss color**. Choose silver or black for each header independently of the fabric or panels. Side LED walls default to silver. The backdrop and drape default to black.

- In **Advanced start > Stage**, choose deck dimensions, rotation, skirting edges, stair count and positions. The positions are from the audience's point of view. Choose between zero and four stair assemblies, set the steps, width and rails. A 4 by 8 ft deck uses six legs. Each smaller deck uses four. Select the finished stage to edit it. Use **Check inventory** to inspect the component list. Resize a physical deck system with its own tool so the displayed geometry matches the quantities.
- To change stage height, select the stage and edit **Height**, or drag the blue handle to lift the whole platform. Front fills start on the front edge of the deck. Equipment resting on the platform follows its vertical movement, including stacked items. This also works for FOH risers and imported stages. The app checks contact with the old top surface within 1 in (2.54 cm). Check floating objects and uneven imported surfaces separately. Flown equipment and tower-supported LED walls stay independent. Use **Ctrl+Z** to undo the height change and the equipment move together.
- In **Truss**, choose an automatic straight run or Global Truss F34 sections. **F34 truss** in the room adds another assembly. Select the assembly to change the finish, number of sections, lifts, chain and hardware. There are 30 straight options, 11 circular or arc options and two rounded corners. Weights for arcs are averaged from full kits. Confirm the actual part, span table, motor variant, chain, attachment and accessories before use.
- In **Advanced start > Video**, set panel dimensions, pixel resolution, rows and columns. Choose **Wall support** before building or select a wall and reopen **LED wall** to update it. Check older events for separate support objects before adding another set.

| Wall support | What to check |
| --- | --- |
| ProX Fantek 992 towers + truss | Two XTF-FT8045 towers support the modeled F34 header. Review the tower travel warning, footprint, mounting interface and load. Tower bases count toward inventory and transport weight. |
| Flown truss | The F34 header sits above the cabinets. Assign the assembly to its supporting run in **Truss & motors**. Review the pickup locations and suspension hardware. |
| Ground support preview | The wall starts at floor level. A ground frame, ballast and their weights are outside the preview. |

Tower and flown walls have one fly bar, one shackle and one steel-core GAC Flex sling per occupied column. Turning off an entire column removes its hardware. Review counts and unit masses in **Inventory**. The rigging estimate includes the modeled header and carried hardware. Add other fittings and cables separately. Have a qualified rigger review attachments, loading and equipment suitability.

- Enter maximum electrical input watts per cabinet, true power factor, circuit voltage and cabinets per group. The starting values are estimates. In the room select the wall and choose **Check circuits and overrides**. In **Power**, configure the service and distros, choose a wall, adjust individual ratings, then choose **Balance this wall**. Review breaker and leg limits. **Export all panels CSV** writes LED-panel-circuits.csv with installed positions. A disabled cabinet drops out of the count. Supply individual nameplate data and all auxiliary loads.
- Use **Truss & motors** to assign equipment to runs and enter the carried share of cable weight. The automatic reaction estimate is for a straight, statically supported two-point run. Use rigger-supplied reactions for arcs or multipoint systems. Check unresolved weights and actual point limits. **Export rigging CSV** creates Rigging-weights.csv. These estimates omit structural design, dynamics and outdoor wind effects.

### Bring in a venue or stage model

1. In **Advanced start > Models**, browse for a file, pick an installed Unreal mesh or choose **Library**. In an open show, use **Quick tools > Import room** or **Stage asset**.
2. Choose the source units and up axis. Rotate to orient the stage, then match the model width to a known dimension. Check the resulting depth and height.
3. For a venue, choose **Set room surfaces**. Drag the four wall handles in the floor plan to the inside faces. In the model elevation, set the finished floor and the lowest clear ceiling above the rig. Select a surface to choose a detected model face or type its inset from the outside edge. Hold **Shift** as you drag to bypass snapping.
4. Under **Upstage**, choose the wall behind the stage or enter a **Custom** angle in degrees clockwise from the top of the plan. The arrow points upstage. For a diagonal layout, the blue outline marks the centered rectangle used to place the stage, seating and FOH. You can still place equipment anywhere inside the selected walls.
5. Check the event layout dimensions, then choose **Apply surfaces**. Use **Save to library** to keep a new reusable copy. Choose **Build event** in the wizard or **Place model** in an open show. The event file includes the geometry, surfaces and orientation.
6. For an existing venue, open **Build > Room surface bounds**. Changing upstage rotates the venue around the center of its floor. Applying the edit fits equipment inside the room. If an object is too large or locked outside the new limits, address it first. **Undo** restores the previous surfaces, orientation and positions together. **Reset** followed by **Apply surfaces** removes the limits and restores the original orientation.

The room uses four straight walls, a level floor and one flat ceiling. Inspect columns, recesses and changes in height separately. Chains for truss, flown drape, LED and PA follow the selected ceiling. Confirm actual rigging points and available chain length separately.

For inventory tracking, select **Track in inventory**, assign a stable product key and enter the unit mass in the displayed units. Use **Inventory** to add owned quantities and availability. A stock CSV carries the counts between shows and does not include mesh files.

| Model type | Installed support |
| --- | --- |
| OBJ, STL, GLB, glTF | Included Windows converter. Keep external buffers, MTL files and other dependencies beside the source. |
| SKP | Requires a compatible local Windows installation of SketchUp. Tested with SketchUp 2024. |
| FBX, PLY, USD, ABC, BLEND | Requires Blender in Program Files. Tested with Blender 5.2. |
| Unreal static meshes | Use **Unreal meshes** to pick from the cooked package. Add new .uasset files and their dependencies to the Unreal project and cook them before standalone use. |

External imports are static triangle meshes with base colors. Limit each import to 500,000 triangles and 128 MB. Simplify larger models and use an uncompressed mesh if a format extension is unsupported. Detailed materials, animations and embedded lights are outside this importer.

Lighting places focused movers on trusses. Fixture previews use the models and dimensions available in the included GDTF library. Some fixtures use simplified parts, a generic control mode or a shared beam for multiple apertures. Use PA coverage in Show planner to check the angles from each cabinet to the listening plane. Sound pressure, phase, reflections, structural capacity, egress and venue capacity require separate review.

## Set up a center LED backdrop

1. In **Quick start** or **Advanced start**, check **LED backdrop**. Leave **Side screens** on for a three-screen show or clear it to use the backdrop alone. Both arrangements include cameras and an FOH switcher.
2. Open **LED backdrop** to set the cabinet dimensions and native pixels per cabinet. Choose a grid preset or **Fit stage width**. This fits whole cabinets to the available width and keeps the current row count. Check the resulting resolution, span, height and power. Use **Pixel map + ports** on this tab to [position cabinets and wire the backdrop](#map-an-led-wall).
3. Choose **Flat**, **Faceted** for angles between cabinets, or **Smooth curve** for flexible cabinets. Negative angles pull the ends toward the audience. Start with **−4°** on a 12-column curved wall and check the amber trace in Top view. Select **Fit stage width** again if you change the curve or stage.
4. **On stage** is the default. The rearmost cabinet surface sits on the back edge and the active span is centered. The planner includes the curved ends and full cabinet depth. **Back edge inset** moves the wall toward the audience. **Flush to back** resets it. Auto-sized decks grow to fit. For a fixed deck, reduce the bend or use **Fit stage width** if the wall is too large. Check any rear stair openings.
5. Open **Full LED editor**. Click a cabinet or drag a rectangle. **Shift** extends the selection and **Ctrl** toggles a rectangle. **Blank** creates an opening and skips those cabinets in the signal chain while keeping the canvas coordinates. **Restore** fills the opening.
6. Enter **Turn / yaw**, **Tilt / pitch** or **Total curve** in half-degree steps, then choose **Apply to selection**. For an asymmetric bend, check **Edit halves A / B**. Leave mixed fields empty to preserve them. **Use wall angles** clears the selected overrides. The top and side previews follow your selection. Check neighboring edges after large turns or tilts. The controls pivot each cabinet independently.
7. Choose **Use backdrop** to keep the changes. **Custom cabinets** recalls the saved custom shape after trying a preset. After building, select **Stage LED backdrop** to edit the wall. Changes to an anchored wall preserve its rear edge, center and deck height.
8. For a suspended wall, choose **Support > Flown truss > Truss & motors**. Use automatic fit or choose straight F34 sections, quantity, finish, motor model, pick count, end inset and chain. Choose **Back to wall** to set **Lift above deck** and **Extra setback**. You can also edit these rig settings in **Full LED editor > Wall support > Flown on truss** before or after building. **Fantek towers** are also available. Check the actual attachments, loads, bracing and suspension with your rigger.
9. Under **Video**, set **Extra gap per side** to move each side screen outward beyond the PA and stair clearance. This leaves the center screen in place.

## Switch cameras at FOH

Enable **Side screens**, **LED backdrop** or **Confidence monitors**. The switcher sits in the center bay of the front-of-house desk. Quick and Advanced start default to two cameras and support up to 12 feeds in **Video**.

The center wall starts on **AUX 1** with the built-in **Stage background**. To use your own graphic, choose **Quick tools > Video switcher / Inputs > Load still...**. Pick a local PNG or JPEG, then choose **AUX 1** next to the new input. Check that **Stage LED backdrop** also has **AUX 1** selected in Screens. **CUT** changes the Program screens while your center graphic stays up.

Keep the original file in place. Shows store its path. If a still goes missing, restore it and choose **Refresh inputs**, or load another image. The limits are 32 MiB, 8,192 pixels per side and 16,777,216 pixels total.

1. Open **Quick tools > Video switcher / Inputs**. This opens the existing switcher or adds one if none exists. Use **Video > Add Video Switcher** only for an additional unit. Drag the switcher tab out of the top bar to keep its monitors visible while you adjust cameras in the room.
2. In **Inputs**, select **PVW** beside **CAM 2**. Confirm the closer shot on the green Preview monitor. The red Program monitor and both Program screens should still show **CAM 1**.
3. Choose **CUT**. CAM 2 goes to Program and CAM 1 returns to Preview. Choose **CUT** again to switch back. Selecting **PGM** on an input takes it directly to Program.
4. In **Screens**, select **PGM** on each wall or projector screen that should follow the cut. For a fixed wide shot on just one screen, select **AUX 1** on CAM 1 in **Inputs**, then **AUX 1** on that screen. Select **PGM** on the screen to rejoin the main feed. Save the event to retain the routes.

**If a shot or screen is missing**

- **CUT is disabled.** Choose a Preview source different from Program and check that the switcher is unlocked. For a second angle, move the room view, then choose **Quick tools > Camera**. The new virtual camera takes the current viewpoint.
- **NDI / Program** sends 1080p30 Program video without audio. Enter a unique sender name, choose **Start NDI** and monitor the receiver count. The sender stays live if you close the tab. Choose **Stop NDI** to stop it.
- **A source is missing.** Check **External sources** for NDI and Spout senders. Use **Refresh inputs** for local sources. To enter a stream manually, type a name and a stream URL or NDI sender name, then choose **Add input**. A listed sender still needs to supply a playable feed.
- **Program changes but a screen stays put.** Check the Program screen count and the highlighted bus on that screen. Unlock the screen if needed. If the image is blank, check the wall's canvas mapping. The cable map documents the planned SDI runs. The switcher controls what appears on the simulated screens.

## Plan the production

- Switch to **Advanced start** to pick cabinet counts, speaker models, rigging positions, LED dimensions and pixels, camera count, front and rear truss fixtures, and FOH position. **Quick start** keeps simple defaults.
- In **Advanced start > Audio**, use **Toe-in / Z** to turn both hangs toward the center, or enter a negative value to point them outward. One motor per hang is the default. Choose a fly-bracket pick for a visual tilt estimate, or use two motors and adjust the tilt. Confirm hardware, angles and loads against the manufacturer's rigging documentation. **Rotate front fills 90 degrees on the deck** places cabinets on their sides.
- In **Advanced start > Audio**, choose flown mains and at least two cabinets per side. Enable **Set each cabinet angle** to set the gaps on both hangs. **Down tilt** sets the first box. Each following angle adds to the one above it. For example, a 3-degree tilt followed by gaps of 2 and 4 degrees gives box angles of 3, 5 and 9 degrees down. Use **Reset angles to default** to start over.
- After building, select one hang to adjust that side independently. Enter splays from 0 to 15 degrees and check each resulting angle. The preview limits the bottom tilt to 85 degrees. **Set all to default** replaces custom angles. Review the top tilt and joint angles under **Show planner > PA loads**. Verify the available hardware settings for your cabinet model.
- To spread lights, choose **Even spread** or **Cross-shoot** below **Aim**. Click **Aim**, then Shift-drag a line in the room. Release to apply the preview. One Undo restores the group. Cross-shoot reverses the assignments regardless of drag direction.
- **Ctrl-click Aim** to highlight fixtures one at a time from stage right to stage left. Click each target in the room. Choose **Skip fixture** to leave one unchanged. Esc ends the sequence and keeps completed placements. Undo reverses one placement at a time.
- For one light, choose **Aim in 3D view**. For several, drag a box from open space around the lights. Shift-drag adds lights and Ctrl-drag toggles them. Dragging a selected object or handle without a modifier moves it. Check the count on the **Aim** button, choose it and click a target surface in the room. Esc cancels. Only visible, unlocked directional lights aim. Aiming stops pan and tilt effects on the aimed heads. Color, intensity, optics and wave controls also apply to compatible selected lights. Mixed sliders adjust each light from its own starting value. **Patch CSV** saves all lighting entries, including overlap and unpatched warnings. See [Light-Options.html](Light-Options.html).
- **Quick tools** includes **Speakers and amplifiers** and **Screen and projector**. Enter width, height, lens distance or throw ratio and offsets. The projector follows the screen. The guides illustrate the projected image envelope.
- Choose **Show planner** and drag its window by the title bar to the desired screen. Close the window to hide it. Choose Show planner again to return to it. **Refresh room** updates positions and quantities. Wait for sync, then **Save** in the 3D window. **Export plan** saves a separate JSON backup. Use **Exports folder** to find planner files in `TSAV Projects/Exports`. Import backups into the matching room to retain object links.
- Use **Inventory** to match stock, add ancillary equipment, record reserved and repair quantities, and export a pull list. Reuse warehouse data between events with stock CSV export and import. One product occupies one row. Keep the exported mass header. The importer reads either `massLb` or `massKg` independently of the current display. Enter commercial costs in USD. Keep the product key to match across shows. Reservations are manual.
- Draw a route in the room or start an FOH trunk in **Cable paths**. Follow the [cabling walkthrough](#route-cables-in-3d) to check signal lengths and current limits.
- **PA loads** uses linked routes, hardware and cabinet counts to estimate supported mass. An initial cable estimate uses 0.108 lb/ft (0.16 kg/m), 3.28 ft (1 m) per jumper and a tail of reference height plus 3.28 ft (1 m) when no route is linked. Enter your own data. Include non-modeled rigging in the inventory separately.
- In **Power**, review feed rating, actual leg mapping, voltage and load data for the installed equipment. Unknowns and unassigned loads must be resolved before using totals. Some assemblies are schematic. Add all individual supplies, processing, rack and FOH loads that are not modeled.
- In **Truck pack**, include doors and usable interior dimensions, payload and warning reserve. Enter real outside case dimensions and measured gross mass or tare plus verified contents. Set case stacking compatibility and top limits. Check unassigned or rejected items. Load order and placement are estimates. Verify access, securement, actual weight and axle loads separately.

## Route cables in 3D

**Quick start** and **Advanced start** enable **Pre-run cables** by default. Clear it under **Include equipment** to start with an empty cable plan. A build and its pre-runs undo and redo together. Open **Quick tools > Top-down cable map** to edit the runs or export a schedule. Choose **View > 3D cable visibility** to show or hide the routes in the room.

- FOH runs follow the rear wall. For feeds to the stage, the planner compares routes along both side walls, including the distance across the upstage end. Truss runs follow the truss to stage right, continue overhead to the upstage wall and drop vertically. The venue boundary serves as the wall for outdoor shows. Check obstacles, support points and access on site.
- Each camera has an SDI run to a switcher input and a separate power lead. A dual PTZ pole needs both connections for each head. Cat6, XLR and power routes follow enabled equipment. Lighting starts a separate DMX run for each truss and universe. Perimeter chains also split after 32 fixtures.
- These runs are editable estimates with 10% slack and a 0.5 m service loop at each end. Confirm the provisional stage-right distribution, network and amplifier locations. Verify the cable type and actual connector at each end, especially motor looms, fixture power and video processors. Check wall feeders and cabinet jumpers separately from the breaker assignments under **Power**.
- Moving an object moves its connected endpoint. Check the bends again after placement changes, especially after changing a truss, room size or desk position. Opening an older show keeps its existing cable plan.

Open **Show planner > Cable paths > Cable colors** for the color key. Filter the view by department and cable type. For example, leave **Video** and **SDI** visible to follow camera signals. With cables visible in the room, Ctrl-click repeatedly over a shared path to cycle through the visible runs. Restore power lines before reviewing camera feeds.

To draw a new chain, try a lighting controller feeding three fixtures. Draw DMX first, then start a separate power route at its actual source. Audio, video and network lines use the same controls.

1. Select the source and choose **Connect power, signal or data in 3D**, or open **Quick tools > Cable paths in 3D**. Keep the routing window beside the room. Choose a cable profile. For an unlisted assembly choose the custom option, name the cable and enter its signal.
2. Use automatic port names or enter the exact **Send port** and **Receive port** labels. To add a socket to the selected object, enter a unique name, any physical connector type and a direction, then click **Add port**. Change labels between clicks to use a different output.
3. Enable **Daisy chain**. Choose **Drop to floor** for a floor run with vertical drops, or leave it off for straight segments. Enter slack, loop length at each end, any length limit and cable weight per foot or meter. For power, enter the verified current limit in **Max amps**.
4. Choose **Start in 3D** and click the source at its connection point. **From selection** starts at the selected object. Shift-click to place bends. Click each destination in order. Each receiver becomes the next source, giving you three leads for three fixtures. **Backspace** steps back through bends and links. **Enter** or **Finish** ends routing. **Esc** stops and keeps completed links.
5. Choose **Open top-down plan and cable schedule** or **Quick tools > Top-down cable map**. Select a route, check the direction arrow and A and B sockets, then verify the path around obstacles. Use **View > 3D cable visibility** to hide completed links while you draw. The unfinished link stays visible.

### Route an LED wall

1. After building an LED display, set panels per circuit in **Show planner > Power > LED panels**. Open **Cable paths > LED walls**. Select the wall and its NovaStar processor. Check the output limits against the actual card, frame rate, color depth and receiver settings. Lower the port budget when needed.
2. Choose a backstage processor or place a control desk at FOH for a trunk to backstage. For fiber, select a compatible extender and verify the required send and receive units. For multi-Cat, enter the number of lines per trunk and check each run against the cable rating.
3. Choose **Preview routing** and check the first and last panel and the pixel load on each port. A chain ends before another cabinet would exceed the port, card or processor capacity. Review the total processor count. For example, 36 cabinets at 128 × 128 pixels each use 589,824 pixels. The next cabinet needs another output at a 600,000-pixel limit.
4. Check the number of power chains and choose **Apply to this wall**. After changing panels per circuit, preview and apply again. Trace the feeder into the first panel, then each jumper from power out to power in. The last cabinet retains an unused output. Compare the panel groups with **Power > LED panels** and verify breaker assignments before exporting the schedule.

### Edit the plan and check the pull

- **Connectors.** Under **Cable paths**, open **Object connectors** to add or rename sockets and set local attachment offsets. These rotate with the object. Choose sockets at both ends of each cable line. Review duplicate uses, reversed ports, missing sockets and adapters. Split bundles when different attachment points require different lengths.
- **Routes.** Use **Continue from B** for one more destination or **Chain on plan** to click several equipment markers. Choose **Finish chain** or press Esc. Check each new lead's connectors and limits. Drag numbered bends to reroute. Dragging A or B creates a custom point. Reattach it to equipment to follow later moves.
- **Signal length.** Compare the path, slack, loops and actual stock pull. Give all leads in a passive signal path the same **Passive link ID**. Chained DMX legs share an ID automatically. Start a different ID when equipment regenerates the signal. Check the limit for the actual cable, signal and equipment. Invalid routes are excluded from the pull list.
- **Current.** In **Power > Cable chains**, each Edison, powerCON or TRUE1 lead counts its receiving device and downstream equipment. Enter the lowest verified limit for the lead and its connections. Missing ratings make the estimate incomplete. Resolve loops, parallel feeds and voltage conflicts. Review multi-circuit walls in **LED panels**. Assign breakers separately in **Loads & patch**. Confirm through-current limits, device counts, inrush and voltage drop with a qualified electrician.
- **Handoff.** Choose **Export cable schedule** for `Cable-schedule.csv` with ports, connector types, lengths, waypoints, quantities and checks. **View inventory** groups pulls by cable and stock length. Verify shortages and add adapters and extra hardware. Wait for planner sync and save the event in the room window.

## Walk through the room

Use **Overview** to see the whole layout, **Audience** to review sightlines and **Top** to check placement. Choose **House up** while editing and **House dim** to preview the stage lighting. These controls leave the DMX levels alone. Press **Home** to recover the whole room. Select **Save image** to export a clean PNG of the current view without the interface. Use **View > Open image folder** to find your images. Choose **Present** to hide editing panels. **Escape** returns to the workspace.

| Task | Control |
| --- | --- |
| Zoom from a fixed position | Turn the wheel to narrow or widen the field of view around the center of the shot. Hold Shift for fine steps. |
| Reset the lens in place | Ctrl+0 restores the field of view set in **Settings > 3D viewer**. |
| Pan or orbit | Middle drag to pan or Alt + left drag to orbit |
| Focus on one item | Select it in the list, then **Focus** or F |
| Move across the floor | Select an item, press W, then drag it from an angled or overhead view |
| Raise or lower it | Drag the blue handle in Move mode |
| Ignore snapping | Hold Shift after grabbing the object |
| Rotate or resize | Choose **Rotate** or **Scale**, then drag a handle |
| Fly through the room | Hold right mouse and use W, A, S, D. Q and E change height. Scroll while holding right mouse to change flight speed. |
| Undo or redo | Ctrl+Z or Ctrl+Y |
| Save, save a copy, open | Ctrl+S, Ctrl+Shift+S, Ctrl+O |

## Adjust your design

Click an editable object in the room to open a workspace. Every workspace has its own tab bar, **Quick tools**, **New window** and **Planner**. Drag a tab along the bar to reorder it or onto another window’s bar to move it. Drop on another workspace’s content to append the tab, even if its bar is covered. Drop away from your own bar and outside the other workspaces to open a new window. Press **Esc** to cancel a drag. To move without dragging, open **Tabs** and choose a numbered window or **Move to new window**.

Closing a workspace returns its tabs to a remaining workspace. The × on a tab closes that tab and leaves the object in the show.

Right-click a tab and choose **Create** under **Tab groups**. Drop more tabs onto its label. Click the label to collapse or expand the group. Right-click the group to rename or ungroup it.

Keep **Light console** and **Video switcher** on a second monitor while working in the room. A detached object inspector shows its object's position when another object is selected. Choose **Select in room to edit** to make it active again.

Use **Planner** to open the Show planner. Drag a department onto a workspace tab bar, or choose **Open as tab**. Its top tab can move like any other tool. Keep one department in the main planner. Choose **Return to planner** to reunite the department with the others. Wait for sync before saving. If two windows have conflicting edits, use **Export plan** to keep a copy before reloading.

The **Cables ON/OFF** button on the view bar and **View > 3D cable visibility** control the same setting. Hiding the routes leaves your cable plan unchanged. Presentation, walk-through and camera feeds hide these guides.

1. Hold Shift or Ctrl while clicking objects to add or remove them from the selection. Check the selected count. An open tab alone does not add an object to a group.
2. Switch to a selected object's tab to make it the primary object. Placement changes act around that object. Enter positions in feet or meters and rotations in degrees, or use room handles. Check locked objects if only part of a group moves.
3. Use **Duplicate**, **Delete** and **Undo** for group edits. Names, visibility and locking apply to the active object. Change physical sizes in the equipment tool so the parts list follows the design. Scaling changes only the appearance.
4. Open **+ Quick tools** in the same window to add equipment, connect devices or export the lighting patch. **Planner** opens the separate in-app production planner. Use **Quick tools** in the room to return to the tools window.


- **Event objects** filters by name or category. Select a hidden or locked item in the list to show or unlock it. The position heading shows the active units.
- **Build > Scenery and props** edits legacy scenery, curtains and generated pieces. Choose the named piece in the builder before applying changes. Seating and tables move in sections.
- **Add light** searches for a manufacturer, model, mode, or geometry type. Select a fixture to create it with a free DMX patch. Select a light to adjust brightness, pan, tilt, zoom and color. Use **Light console** for groups and **Light show** for cues and playback. A live manual adjustment leaves the stored scene unchanged. Another cue or live DMX can change the preview.
- **LED wall** opens the selected wall or starts a new draft. Select a cabinet, choose a layout and check the canvas message. Commit the draft to create the wall. Closing an uncommitted draft adds nothing.
- **Quick tools > Video switcher / Inputs** opens the camera monitors and screen routing controls. See [Switch cameras at FOH](#switch-cameras-at-foh).
- **Open** lists projects by modification time. Use **Show folder** to bring in a .tsav from an earlier package and **Refresh** to find it. **Previous save** recovers the last replaced version as a separate unsaved copy. Save manually before closing.

## Check a light before using it on a show

The light picker offers 1,706 light profiles and 30 additional accessories and control devices. Search **Show pack** for the 1,164 additions. In the fixture gallery, select **Art-Net encode passed** for profiles that produced normal and blackout DMX frames in software. **Preview lights only** lists modes needing review. Physical fixture output still needs testing. The gallery includes all 1,771 profiles. See **ShowFixtures/Fixtures.csv** for model source and channel review notes. The new pack uses one selected mode per profile. Multi-head devices share a preview axis and grouped pixel color. Open **FixtureReview/Fixtures.html** in the Windows folder. Search by model and check the mode, channel count and geometry notes. A primitive part is a simplified shape, which can be as small as a lens. A generic mode provides preview controls. Check the fixture's actual DMX chart before using that patch with a console.

The **Fine Art FINE 1000L BSWF** and **FINE 320 BEAM** source archives failed integrity checks on their descriptions. Their previews retain the existing catalog data. The 1000L uses a generic mode. The 1 cm **MadMapper Controller** represents a virtual device.

## Build and check

The Windows target uses UE 5.9 with DirectX 12 and Shader Model 6. The standalone target excludes editor integrations. Use the project root in PowerShell and close the editor before rebuilding its loaded modules.

```powershell
.\Build\Start-TSAVPreVis.ps1 -Build
# After closing the editor
.\Build\Package-TSAVPreVis.ps1 -Configuration Development
.\Build\Test-TSAVPackage.ps1 -Render
```

After rebuilding ShowFixtures, run `python Plugins/TSAVLEDTools/Scripts/BuildArtNetRanges.py` from the project root to regenerate the shared optical channel ranges. The lighting console reads these from ShowFixtures/OutputRanges.json. If a function is unrecognized, the transmitter leaves it at zero.

After changing the imported GDTF set, refresh the lens layouts with `python Plugins/TSAVLEDTools/Scripts/ExtractFixtureLayouts.py` before packaging. The script reads `Saved/GDTF_Import` by default and also accepts a source directory. The rendered test run supplies the screenshots and gallery for the packaged copy of `Start-Here.html`.

The Development package and tests default to `Saved/Packages/TSAV59Live`. The test script creates isolated projects under `Saved/NativePackageReview`. Omit `-Render` for headless checks.

| Test option | Coverage |
| --- | --- |
| `-Suite Events` | Guest counts, layouts, stage contents, front fills, FOH dimensions, equipment and undo |
| `-Suite Phase2` | Saved projects, shared units, LED drafts, support changes, column hardware and workspace |
| `-Suite Production` | Independent stacks, tap tempo, six chase lanes, loopback Art-Net packets and practice playback, selection, drape, 3D cables, stage height changes, F34, imports, PA angles, group aim and planner |
| `-Suite Production -Render` | Tests window transfers and tab reordering, Quick tools, group selection, embedded planner and the 3D-to-plan cable map |
| `-Suite Fixtures` | Fixture catalog, model and offline DMX encoding checks |

Render mode records event views and publishes the searchable gallery and light picker thumbnails to Windows/FixtureReview in the Development package. Keep this folder with the app. After rebuilding a catalog, rerun the fixture suite with -Render to refresh its images. Hardware, photometry, manufacturer likeness and individual DMX charts require separate verification.

Run the planner tests with Node 22+ from the project root. The source tree includes the test instructions in `Build/ShowPlannerTests/CONTRACT.md`.

```powershell
node --test Build/ShowPlannerTests/*.test.js
```

The Development command-line test `-Unattended -NullRHI -TSAVPlannerQA -TSAVPlannerBridge` creates an isolated test bridge when launched with a fresh `-UserDir`. Run `node Build/ShowPlannerTests/live.test.cjs <test-Saved-directory>` against that test instance only. Write StopPlanner.txt to that test Saved directory to verify a synced save/load and close the test.
