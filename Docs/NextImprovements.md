# Event Production Planner · Next improvements after 5.9.27

These are proposals for a future release. Each row describes a concrete result to test on a real show.

## Where to start

1. **Revision-aware crew paperwork** would make a late change easy to act on. Move a screen after paperwork goes out, then print a single department update with only the changed runs, labels, cases, assignments and schedule lines.
2. **Serialized cases and kits** would save the most scanning at the dock. Scan one sealed case, confirm its last verified contents and open an exception list when an item is swapped.
3. **Cable fault tracing** would connect paperwork to the room. Scan the far end of a bad line, identify the failing segment, highlight the replacement path and reprint only the affected labels.
4. **Rehearsal reports** would connect show programming to a repeatable test. Run the timeline with outputs disarmed and compare the expected cue times against recorded events, missing assets and late acknowledgments.

## Design and visualization

| Area | Proposed upgrade | Practical test |
|---|---|---|
| Project startup | Company show templates | Start with standard departments, room defaults, kit options, quote terms and schedules without copying old client details. |
| Show builder | Linked design options | Compare two stage sizes and three screen packages while keeping common room measurements synchronized. |
| Imported venues | Survey calibration | Pick two measured points, set scale and orientation, then check a third point and save named landmarks. |
| 3D workspace | Shared saved viewpoints and markups | Bookmark a client view and leave a note tied to a specific object for the next edit. |
| Graphics and presentation | Performance presets by room | Measure a rehearsal pass and recommend settings that keep LED text readable on the target computer. |
| Seating and furniture | Seating revision comparison | Flag newly obstructed or removed seats after a riser, table or camera moves. |
| Stage and stairs | Numbered assembly sheets | Match deck IDs, leg packs, stair locations and skirt lengths to a printed build sequence. |
| Truss and rigging | Trim alternatives | Compare pickup locations and estimated equipment loads before and after a trim change for rigger review. |
| Drape and scenic | Fabric and hardware cut sheets | Turn a curved or broken run into labeled sections, fullness, upright counts and a pack list. |
| FOH | Operator workstations | Place desks, racks and monitors as a unit and check chair, aisle and access clearances. |

## Systems engineering

| Area | Proposed upgrade | Practical test |
|---|---|---|
| Audio and PA | Measurement import | Compare measured arrival times at several seats with the prediction and record approved delay adjustments. |
| Audio patch | Stagebox and split sheets | Follow a microphone through every stagebox, split and console channel and print both department lists. |
| Wireless | RF inventory and coordination exchange | Import coordinated frequencies, assign receiver and transmitter serials and print frequency cards with battery changes. |
| LED video | Tile replacement records | Select a failing cabinet in a wall map, identify its serial, batch, data chain and spare, then record the replacement. |
| Projection | Lens library and shadow checks | Compare lens options for throw and shift, then test whether scenery crosses the projected image. |
| Cameras and multiview | Operator handoff presets | Transfer pan, tilt, focus, zoom and iris settings between operators and recall a known starting position. |
| Switcher, NDI and Spout | Backup source rehearsal | Simulate losing an input, switch to its designated backup and record recovery time. |
| Cabling | End-to-end fault tracing | Scan an endpoint, highlight every intermediate port and show compatible spare cables by length and bin. |
| Power | Phase balancing suggestions | Compare estimated phase totals, propose circuit moves and produce a revised patch for qualified review. |
| Network | Signal and switch-port documentation | Map VLANs, multicast sources, fiber pairs and spare ports, then identify paths sharing one switch or trunk. |

## Lighting and live production

| Area | Proposed upgrade | Practical test |
|---|---|---|
| Fixtures and patch | Fixture substitution assistant | Preview changes to addresses, channel modes, custom colors and gobo slots when substituting another fixture. |
| Aim and focus | Focus call sheets | Generate focus zones and printable aim references, including before-and-after targets for each fixture. |
| House lights | Zone handoffs | Preview the exact zones and dimmer levels affected by a room preset before handing control to the venue. |
| Light console and scenes | Tracked cue editing | Change an attribute across selected scenes, preview affected cues and stop propagation at a chosen cue. |
| Effects and lasers | Moving scenic overlays | Review visualization masks against the positions of scenic objects throughout a cue sequence. |
| Blind mode and outputs | Output comparison | Show what will change on each universe and how long the fade will take before leaving Blind. |
| Timeline, MIDI and timecode | Full rehearsal log | Record expected and actual audio, video, lighting and MIDI timing plus missing media or dropped triggers. |
| Blocking | Performer crossing review | Compare two movement takes and flag overlaps at entrances, stairs and scenic changes. |
| Operator settings | Named control profiles | Recall controller bindings, dead zones, sensitivities and window layouts by workstation. |
| Design checks | Review assignments | Turn an unresolved finding into a task with an owner, due time, resolution note and retest. |

## Office, warehouse and onsite operations

| Area | Proposed upgrade | Practical test |
|---|---|---|
| Team sync | Named users and access controls | Give the warehouse picking access without exposing client rates, private travel or payroll. |
| Calendar, travel and crew | Hotel, shuttle and turnaround planner | Group passengers by flight arrival and hotel and flag a pickup that cannot reach crew call in time. |
| Paperwork, messages and revisions | Department change sheets | Compare against the last acknowledged version and issue only the affected pages. |
| Inventory, kits and returns | Sealed case checkout | Verify a complete kit once and check it out by case, with individual exceptions at return. |
| Maintenance | Service thresholds | Flag gear by operating hours, inspection dates and repeat repair costs before it is allocated. |
| Rentals and POs | Invoice matching | Compare vendor invoice, approved quote and actual receipts and flag missing credits or extra days. |
| Warehouse and picking | Dock-aware picking | Route through actual bin locations, one-way aisles and staging lanes to the assigned truck door. |
| Truck packing | Multiple trailer and delivery models | Compare rigid trucks, trailers and partial unloads using measured vehicle data and scale records. |
| Field guide and QR | Offline results queue | Identify the device and operator, resume interrupted transfers and review conflicting scans individually. |
| Proposals and changes | Client approvals | Capture the approved proposal version, options and signed changes while preserving internal costs. |
| Timecards and budgets | Labor rule profiles | Estimate and reconcile minimum calls, travel time, split shifts, meal penalties and overtime by agreement. |
| Post-show | Closeout rollup | Collect approved time, invoices, damage and open rentals into a final margin report with named follow-up owners. |
| Project files and recovery | Portable show archive | Collect room, media, custom fixtures, field documents and revision history with a missing-file report. |
| Installation and help | Upgrade rehearsal and guided diagnostics | Run an install, repair and rollback on a disposable Windows profile and produce a shareable diagnostic report with personal paths removed. |
