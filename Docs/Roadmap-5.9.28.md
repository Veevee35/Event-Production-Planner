# Event Production Planner · 25 improvements after 5.9.28

These 25 proposals are now part of [Windows 5.9.29](Standalone.md#field-and-show-tools-in-5929). The groups follow the original build order. Each row includes a test a crew can run on a practice show.

**Start with the first five.** Use a two-room conference with one shared camera kit, two trucks, one loading bay and a late crew change. The pilot succeeds when each handler knows what to move, where to take it and which printed instructions to use.

## Priority 1 · Reduce mistakes at prep and load-in

| # | Improvement | What the crew gains | Acceptance example |
|---|---|---|---|
| 1 | **Timed room-to-room transfers** | Reserve shared equipment for part of a booking and print a handoff slip with the releasing lead, receiver and travel time. | Release the camera kit in Ballroom A at 10:00 with a 20-minute transfer. Flag a 10:15 call in B. Move it to 10:20 and show one physical kit on the warehouse pull. |
| 2 | **Cable loom assembly cards** | Turn a bundle into a bench drawing with trunk length, numbered tails, breakout lengths, connector orientation and a label at each branch. | Build a six-leg loom with four short tails and two long ones. The card shows all six at both ends. Swapping two destination tails leaves the other four IDs intact. |
| 3 | **Thermal printer calibration** | Save a measured feed correction and printable margins per printer and tape size. Catch scaling and clipping before printing a whole show. | Print a 100 mm reference strip that measures 98 mm. Apply the correction, remeasure and scan both ends of a sample cable. Switching printers leaves the first profile intact. |
| 4 | **Loading dock appointments** | Reserve bays across bookings using arrival, unload duration and clearance time. Drivers get a bay number and an arrival window. | Book Bay 1 from 08:00 to 08:45 with 15 minutes to clear. A second 08:50 arrival conflicts. Offer 09:00 or an open Bay 2 and update the driver copy after selection. |
| 5 | **Crew replacement handoff** | Reassign the departing technician’s calls, tasks and department responsibility in one review while keeping the original response history. | Replace the video lead after packets go out. Flag a conflicting call for the first alternate. Choose a free alternate and prepare the withdrawal and replacement packets without transferring a personal flight. |

## Priority 2 · Make the design buildable

| # | Improvement | What the crew gains | Acceptance example |
|---|---|---|---|
| 6 | **Scaled floor plans and set-out dimensions** | Give installers a printable overhead plan with a shared datum, measured offsets, page scale and a dimension check. | Choose stage center as zero. Export at 1:50. A 5 m stage edge measures 100 mm on a full-size print and the lectern offsets match the viewer. |
| 7 | **Stable seat and table assignments** | Import guest assignments and preserve seat identities through layout changes. Front-of-house staff can print an exception list. | Assign 120 guests, remove six occupied chairs and insert a new front row. Exactly six guests need reassignment. Everyone else keeps the original seat. |
| 8 | **Case access through the venue** | Check the route from truck to room against door openings, turns and freight elevator dimensions before dispatch. | Try an 85 cm wide case at an 80 cm doorway with tipping prohibited. Identify that doorway, then test a wider route through the loading hall. Flag unmeasured turns for a site check. |
| 9 | **Rack elevation editor** | Lay out rack devices, drawers and blank panels by rack unit. Print front and rear elevations against the same device IDs used on the patch. | Put a 2U receiver at U5–6 in a 12U rack. Reject another device at U6, accept U7 and preserve the receiver’s existing cable IDs when it moves. |
| 10 | **Power loss impact preview** | Trace a planned feed outage to affected equipment and the downstream services that depend on it. Keep the simulation offline. | Mark the feed to an LED processor unavailable. Show the picture loss on its wall even though the cabinets still have power. Restore the feed and leave all circuit assignments unchanged. |

## Priority 3 · Check signals before rehearsal

| # | Improvement | What the crew gains | Acceptance example |
|---|---|---|---|
| 11 | **Remote contributor audio returns** | Build a mix-minus grid that shows what each remote guest hears and exposes accidental returns of their own microphone. | Give guests A and B the room mix and each other’s audio. Feeding A into A’s return flags that cell. Removing it leaves B’s return unchanged. |
| 12 | **Intercom station assignments** | Plan talk, listen and call permissions by role, then print beltpack cards and count required headsets. | Assign two camera operators and a stage manager to production. Give the manager a private backstage channel. The camera cards omit backstage and the pull includes three headsets. |
| 13 | **Venue-owned DMX reservations** | Protect address ranges reserved for house equipment, including fixtures missing from the room model. | Reserve universe 2 channels 101–120. Automatic patch skips the range and manual placement of a 16-channel fixture at 95 explains the overlap. |
| 14 | **Content proof across displays** | Preview the actual slide or graphic on each assigned crop and identify titles, captions or logos cut off by the wall map. | Mark a sponsor logo on the source image. Crop only the side wall through that logo. The proof flags the side wall and shows the remaining visible portion without changing either map. |
| 15 | **End-to-end lip-sync measurements** | Record measured picture and audio offsets by destination and prepare a correction worksheet for the operators. | Log audio 80 ms early on the main screen and 20 ms late on the stream. Show separate directions and values, then retain both original readings after a retest. |

## Priority 4 · Improve live operation and recovery

| # | Improvement | What the operator gains | Acceptance example |
|---|---|---|---|
| 16 | **Repeatable camera focus pulls** | Store near and far focus marks per camera and rehearse a timed transition without changing framing. | Pull focus from the lectern to a panelist over two seconds. Verify that pan, tilt, iris and zoom stay fixed and the recorded move plays back at the same distances. |
| 17 | **Speaker timer and private prompts** | Send the remaining talk time, overrun and short stage-manager messages to a confidence monitor independently of Program. | Add two minutes mid-talk and display “Wrap after this slide.” The speaker sees both changes. Program and the recording remain clean. |
| 18 | **Manual holds in a timed show** | Let the caller pause a flexible segment until a presenter is ready while preserving fixed-time commitments. | Hold a walk-on for 45 seconds in internal-clock mode. On Go, fire the sting once, shift the following flexible cues by 45 seconds and flag any overlap with the fixed stream start. |
| 19 | **Prop handoffs in Blocking** | Attach a prop to a performer for part of a take and transfer it to another person or a set piece. | Pass one handheld microphone between two speakers. Scrub backward across the exchange and verify the correct person holds it, with one microphone on the pull throughout. |
| 20 | **Interrupted session recovery** | Recover unsaved edits into a separate draft after a crash, with a clear timestamp and all external outputs disarmed. | Save a practice room, move a truss and edit a cue. Interrupt the test process after a recovery checkpoint. Reopen the draft with both edits and confirm the saved original is unchanged. |

## Priority 5 · Improve stock accuracy and job costing

| # | Improvement | What the office gains | Acceptance example |
|---|---|---|---|
| 21 | **Expiring equipment holds** | Distinguish tentative requests from confirmed pulls, with a named owner, an expiry and a queue of competing requests. | Two prospective shows want the same four projectors. Let the first hold expire. The next planner sees four available and can confirm them without creating a second allocation. |
| 22 | **Blind warehouse cycle counts** | Count a shelf independently of the expected quantity and reconcile legitimate movements during the count before approving adjustments. | Start with ten units, check one out during counting and scan nine remaining. Show zero variance. A duplicate scan cannot raise the count. |
| 23 | **Consumable stock and job usage** | Treat tape, batteries and other expendables separately from returnable rentals. Charge the job for actual use and surface reorder needs. | Issue 24 batteries at $1 each and return eight unused. Charge $16, reduce stock by 16 and leave no missing-equipment warning. |
| 24 | **Equipment rate calendars** | Price prep, travel, show and dark days using a company rate card while holding the gear for the entire booking. | Price a $100 daily item for two full show days, one half-rate prep day and one free travel day. The estimate shows $250 and inventory stays reserved for all four days. |
| 25 | **Loss and damage claims** | Connect a missing or damaged serial to evidence, replacement cost, client recovery and the job’s outstanding balance. | Record a $600 repair and a $400 reimbursement. Show a $200 net cost in closeout, count the repair once and keep the unit unavailable until service releases it. |
