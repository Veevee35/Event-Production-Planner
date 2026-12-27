# Spatial studies in 6.3.0

Open a working copy of your event. Save the room, then choose **Show Planner > Refresh room > Engineering**. The five new views use the current room positions and simplified equipment geometry. They are planning views in Show Planner. They do not send commands to the lighting desk, cameras or LED processors. Save your project after saving studies.

## Register and trace a surveyed room

1. Under **Survey**, select the matching ASCII file type, then **Load point cloud**. Use XYZ, PTS, PLY or OBJ up to 32 MB, or CSV up to 8 MB. OBJ imports vertex positions from photogrammetry exports. Faces, normals, texture references and materials are ignored. For binary scan formats, export text vertices from your survey software first.
2. Select A and B on a known baseline, then a third point C outside that line. Enter their surveyed room coordinates. Choose **Check fit**. Check the residual at C and verify an independent fourth measurement. Use **Reflect across ABC** only when the room orientation requires it. **Save registration** stores a deterministic sample of up to 18,000 points. Retain the original file separately.
3. Open **Scan tracing**. Choose **New trace**, select the registered survey and enter a descriptive name. Use **Plan** for an outline. Set the lowest and highest sample elevations to isolate a wall or remove the floor from view. Scroll to zoom, drag to pan and click near a visible point to snap. The dashed lines show the room footprint in plan. **Undo point** removes the last vertex.
4. Trace in order without crossing the outline. For four corners, choose **Join last point to first** instead of clicking the first point again. Adjacent plan positions must differ by at least 20 mm. Enter the common bottom, wall height and thickness. Check the perimeter and area in plan, then inspect **Orbit**, **End** and **Front**. The area uses the horizontal polygon and assumes a simple loop.
5. **Use as walls in spatial studies** includes the traced wall segments in Seat view, Shot planner and Clash review. Choose **Save trace**. **Vertices CSV** includes the original samples in room meters and the wall settings. Store up to 64 outlines with 160 vertices each.

An outline stays fixed in room coordinates if its registration changes. Recheck the overlay after adjusting the survey. The trace creates review geometry. It does not replace the native room bounds, the imported venue mesh or the separately maintained Obstacles list in the acoustic and cable studies.

## Review a seat

Choose **Seat view**, then select the target and a seating section, row and seat. Alternatively, click a blue point on the plan. Green marks the target and amber marks the viewer. Adjust eye height above the seating reference and horizontal field of view, then choose **Check seat**.

- **Trace points clear** checks the center and four inset positions for a screen. A stage or lectern uses one presenter point. For curved walls the target samples use a flat reference plane through the wall center. Inspect the individual cabinet envelopes in perspective. **Include seated head envelopes** uses one common eye height and a small box around each head for sight tests. The drawn silhouettes are approximate.
- **Trace against imported venue mesh** additionally checks the runtime's venue collision data when available. It does not render the venue textures. Check the mesh in the main 3D room.
- **Letter arcmin** estimates the apparent height of a letter centered on the display. Enter letter height as a fraction of the physical screen height in percent and specify the desired angular size. Test actual slides at the output resolution.
- Audio includes the number of enabled PA group patterns covering the position. To add a predicted level and first arrival, enter cabinet responses under **Sound** and calculate the listener map first. Revisit the seat after changing a speaker.
- **Active beams** counts supported fixtures whose current beam cones contain the viewer's eye. The relative exposure indicator sums normalized levels divided by squared distance. It does not estimate lux, glare limits, shadowing or gobo effects. Refresh the room after changing a look.

Choose **Remember view** to restore the position when reopening the study. **Seat CSV** exports the current result. Check that the same physical seat still exists after altering the seating layout.

## Rehearse LED faults

Choose **LED processor** and save a study for the wall. The simulation uses that study's proposed data order. Without a saved study it reads available manual patch numbers. Unpatched cabinets allow visual faults. For redundant-feed tests, save a layout with **Return on second group** or **Mirror chassis** first.

In **LED failures**, choose the wall and click a cabinet in the 3D view or enter its one-based column and row. Choose a fault and **Add fault**. You can layer up to 100 faults per wall.

| Fault | What to inspect |
| --- | --- |
| Dark cabinet | The selected cabinet goes dark. Its data output still passes traffic in this scenario. |
| Brightness or Color shift | Adjust the relative level or choose a tint. Compare adjacent cabinets. |
| Dead pixel | Enter one-based local X and Y pixel coordinates. A pink dot exaggerates the defect for viewing. |
| Break primary before tile | The primary feed stops at the selected tile. A working reverse feed restores downstream tiles in teal. |
| Break return before tile | The reverse feed stops at the selected tile from the far end of the chain. With both breaks active, check the isolated section. |

Adjust orbit and elevation, then **Rotate view**. **Status CSV** reports every active cabinet, route, step and defect. **Undo last** removes a single injection. **Clear** followed by **Save scenario** clears the stored exercise. Confirm real backup direction, data pass-through and wiring before using a scenario as a field checklist.

## Build a numbered shot list

1. Place your cameras, refresh and open **Shot planner**. Choose **New shot**, enter a title and assign a camera. Enter seconds from the start of the production and the planned duration. The list sorts chronologically.
2. Enter focal length and active sensor width in millimeters. Copy an available room target or enter a manual XYZ aim. A copied target is a fixed coordinate. Check it after changing the layout.
3. Enter the distance and heading of a straight camera move. Zero degrees points along room +X and 90° along +Y. Set the action axis, reframe rate and camera travel speed. Enter the operator instruction.
4. Choose **Preview**. Inspect the 16:9 frame, center mark, thirds and inset guides. Scrub **Move progress** to check a linear move with a fixed aim. **Save shot**, then add a different camera and another time slot. Select a numbered shot to edit it.
5. Review double bookings, inadequate reset times, close consecutive framings, action-axis crossings and changed camera positions. Export **Shot list CSV** for the operators.

The planner uses the camera anchor as the lens center. Reset time uses the larger of the straight-line return time and angular reframe time. Allow extra time for physical obstacles, zoom and focus. Axis checks compare consecutive cameras aimed within 1.5 m of the same point. The list supports 600 shots. It does not move the actual cameras or trigger transitions.

## Coordinate infrastructure and reroute a run

In **Clash review**, set the equipment gap and select **Check room**. Review overlaps, insufficient space, projection conflicts and cables. Select a row to isolate the pair. The suggested offset separates that pair's axis-aligned bounds. Check all other equipment after any move. Touching parts may represent intentional mounts.

The view compares yaw-oriented bodies, active survey walls, exclusion volumes and straight cable segments. Projection checks use the lens-to-screen volume, including individual rasters from a saved Projection study when available. Unknown geometry, individual seats, furniture and moving equipment between sampled positions need separate review. The screen lists assumed camera, hoist, fixture and projector dimensions where the room lacks a measured body.

For a cable conflict, set **New cable height**, check the room, choose the **Cable** filter and recheck. Select the row and **Propose reroute**. The solver uses a horizontal route with vertical endpoint drops and conservative exclusion boxes around equipment, beams and traces. If no route fits, adjust the height or review the endpoints. LED cabinet chains use the separate wall wiring editor.

Compare the amber original, green proposal and required length with stock. **Apply reroute** replaces the intermediate bends and follow points of that run after a fresh check. Verify its identities, physical route and updated paperwork in **Cable paths** before saving the room. **Save settings** stores the gap and route height separately. **Findings CSV** exports all categories.

Use qualified field review for actual mounting, rigging, access clearances and travel paths. These studies do not certify an installation.
