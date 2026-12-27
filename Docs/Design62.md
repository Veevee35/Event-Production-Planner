# From design desk to loading dock

Event Production Planner 6.2.0 adds revision control, drawing review and strike planning. Start with a spare booking and two copies of the same saved room. Keep a backup of the original project and the server database.

## Connect the design desks

1. Update every computer and the server kit together. Run **serve** against the existing database. An administrator creates a separate planner key for each designer. The Show Operations login and the room login are independent.
2. Use **Show Planner > Share layout**. Enter the production server URL and key and join the same booking on both computers. Verify the project name. A room saved independently under another project ID cannot join its design history.
3. Use **Claim** for live movement and rotation, then **Release**. Avoid moving the same object on a second PC. Shared movement still uses short leases. Save the project on each computer.
4. Use **Design revisions** for additions, removals, equipment properties, the lighting show and cable routing. The first design lead chooses **Compare again**, selects the intended records, enters a reason, and chooses **Publish selected → server**. Objects still held by someone else and changes to an outdated version are rejected.
5. On the receiving desk, finish any drag, stop playback, disarm Art-Net and save a recovery copy. Compare the results. Select only what should change, then choose **Apply selected → room**. Check references, fixture addresses, cable endpoints, cue targets and the room’s Change impact before saving.

### Understand the comparison

- **Local only** means publish to add the object to the shared design. Applying the missing server copy removes it locally. **Shared only** works in the opposite direction. **Allow removals** is a separate acknowledgment for either action. A room comparison can contain legitimate differences, so check each row.
- A publication uses the exact last-seen version of each selected item. Concurrent changes to different items can coexist. A competing change to one of the selected rows rejects the whole publication. Refresh and reconcile that item first.
- The native exchange supports up to 2,000 unlocked stage, truss, drape, fixture, PA, screen, LED, confidence monitor and lighting program actors within the native state limit. Lighting programming is one record. Routing and port assignments travel as a separate cable plan. A cable conflict needs review of the entire cable plan.
- The room, seating, cameras, imported geometry, locked objects, other planner tabs, event defaults and external media dependencies stay local. Exchange a common updated project when those change. Asset files can travel separately through **Media**. Never load unreviewed programming while controlling a physical system.
- **History** searches the most recent 100 matching published changes by author, name, ID or reason. To reverse the latest change to an item, enter a reason and choose **Revert this change**. A new shared revision restores that item’s previous state. Apply it on each desk. Live position moves and unpublished edits remain in the local save and undo workflow.

## Synchronize media before doors

Use **Share layout > Media > Choose and publish file** in the Windows app. Choose a permitted video, audio, graphic, model, profile or data file. The picker accepts MP4, MOV, WebM, MP3, WAV, FLAC, PNG, JPEG, GDTF, IES, MVR, OBJ, STL, GLB, TSAVMODEL, TSAVSHOW, CSV and JSON. File transfer support does not imply the player or importer understands every codec or format.

Use a distinct filename of at most 100 characters. Names are normalized for Windows. Publishing the same name replaces the active manifest after confirmation. Only explicitly published files travel. Join the same booking and room on each receiving computer and leave **Auto receive** checked. Each 1 MiB block is verified with SHA-256. Planner checks the ordered block list and reads the local copy back before marking the file verified.

**Open media folder** shows the project's cache under SharedAssets. Use the matching manifest ID and the Media-prefixed filename. Re-link files in the project, test playback and save. **Verify and repair** checks the cache again and replaces a damaged copy after a complete download. If interrupted, reconnect and repeat the verification. Automatic transfers pause during Show Lock. Plan storage for the database, backups, older chunks, the local copies and temporary downloads. The maximum individual file is 2 GiB. Transfer large assets before the event.

## Lock the approved booking

Have an administrator join the same room, open **Design revisions**, enter a reason and choose **Lock show**. Confirm the lock on every attached desk. Try a harmless move on a rehearsal copy. Movement, duplication, deletion, shared publication, patch and configuration edits through the protected command paths are inhibited. The server also protects the booking's saved equipment, patch and room references. Show calling and communications remain available.

Only an administrator can change the shared lock. To edit, enter a reason and choose **Unlock show**. If a locked desk disconnects, rejoin the same server and booking before unlocking. Check every station after opening a different room or restarting. This is an editing safeguard for attached desks. It cannot control standalone files, independent consoles, disconnected stations that missed the lock or physical equipment. Keep the existing output controls in use.

## Produce a drawing set

Open **Drawing set** in the main Show Planner. Enter the title, revision and drafter. Preview the plan and elevations. Move **Section X** to cut through the equipment of interest and examine **3D** for orientation. Choose **Export drawing set** and open the HTML in Exports. Use A3 landscape or save to PDF. The first four sheets show the plan, front, side and X section. The assembly schedule maps the numbered references to equipment IDs, model, count, XYZ, yaw and available dimensions.

These drawings use simplified equipment envelopes with yaw at the modeled anchor. Reference Z may be the pivot, center or mounting point. Verify actual trim for each fixture and supply missing dimensions. An 80 mm symbol stands in for an unknown dimension. The section includes intersecting envelopes. Use measured coordinates and approved manufacturer details for installation. Do not scale the print or use it as a structural sign-off.

## Review a design and record field changes

1. In Show Operations, issue a proposal to the intended client or publish the field guide for the crew. In **Share layout > Review**, select the exact recipient. The default audience is assigned field staff. Add a saved camera view as a JPEG of up to 1 MiB if desired. Check names and image contents before issuing.
2. **Issue current geometry** creates a numbered drawing for that recipient. It contains equipment names, reference geometry and the optional image. Reviewers open the booking in the browser and refresh. Each audience sees its current sheet. Issuing a new sheet supersedes the previous one. **Withdraw drawing** removes the selected audience's active sheet.
3. Choose Top, Front, Side, 3D or the attached photo. Rotate the 3D view with the slider. Tap the drawing and select a specific object or the entire view. Client options are Comment, Approved and Revise. An approval applies to this drawing reference and leaves the commercial proposal decision separate.
4. A field operator can submit a measured position in room XYZ metres, a replacement, a cable path note or an installation report with a photo. An online connection is required. Wait for the submitted confirmation before leaving.
5. The designer opens **Refresh reports**. Use **Show pin** to see the exact issued view. **Use measured position** offers a local, undoable move only for a matching movable item whose original location still agrees. Review older positions, substitutions and cable changes manually. Enter a disposition and reply, then **Record review**. The reporter sees it on refresh. Save the room, publish the approved changes and export the as-built CSV. Review displays the latest 250 notes for that project.

## Plan the return trucks

Under **Trucks & field > Strike & reload**, choose **Crew & timing**. The start defaults to the booking return time. Replace it with the actual teardown call in warehouse time. Enter crew count, loading time per case, return destination and transfer time.

**Reverse load-in** replaces the task list with the installation dependencies in reverse. For example, if a screen depends on a stage during setup, the stage waits for that screen during teardown. Leads must confirm the proposed sequence. Edit durations, release times, assigned leads, exclusive work areas, prerequisites and crew requirements. Match the same case to several tasks when equipment is shared.

Assign return vehicles and calculate their pack under **Truck runs**. The strike sequence follows each return manifest. A case waits for all assigned tasks or for all teardown work when none are assigned. The planner flags insufficient staff, circular prerequisites, unassigned or rejected cases, late dispatch and a later booking that needs the same case ID before its estimated return. Verify identifiers, driving time, loading labor, turnaround and actual location. Export **Sequence CSV** for the dock lead. No booking, driver or inventory status changes automatically.
