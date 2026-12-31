# Event Production Planner

Plan and preview live events in 3D on Windows.

**Windows 6.10.1** checks damaged shows before opening them, clears old switcher commands and rehearsal video when a booking changes, and corrects stock, truck, LED and quote calculations. See the [release notes](Releases/v6.10.1.md) and [regression tests](Build/QA/README.md).

**Crew** sits next to **Show planner** in the 3D viewer. [Start a crew server](Docs/Standalone.md#pair-a-phone-and-rehearse-a-camera-cut), email personal invitations with **Copy info** or print reusable QR cards. Turn on **Rehearsal mode** to follow Program, Preview and Multiview on a phone. The [EPP Crew Android test app](AndroidCrew/README.md) is a separate install.

**Windows 6.0.1** updates seated and standing guests and refreshes the [Windows tutorial screenshots](https://veevee35.github.io/Event-Production-Planner/seating.html).

**Windows 6.0.0** adds [cross-department change review](https://veevee35.github.io/Event-Production-Planner/impact.html), [engineering studies](https://veevee35.github.io/Event-Production-Planner/engineering.html), [invoicing](https://veevee35.github.io/Event-Production-Planner/invoices.html) and an [optional production server](Build/ShowServer/README.md) with mobile reporting and client reviews. [Browse all tools and workflows](https://veevee35.github.io/Event-Production-Planner/tools.html).

Use **Event calendar** or **Show inventory** at startup to schedule crew, travel and truck runs and check shared stock before building a room. [Plan a show and catch double bookings](https://veevee35.github.io/Event-Production-Planner/calendar.html).

Use the **Show operations** tabs to register equipment, scan returns, compare cross-rentals, issue personal crew schedules, prepare multi-truck loads and print QR labels. Check the budget and departure readiness, take the field guide offline or recover a prior room revision. [Follow the Windows operations guide](Docs/Standalone.md#run-a-show-from-prep-through-return).

[Issue revision packets, scan sealed cases, trace patch faults, plan networks and measure cue timing](Docs/Standalone.md#field-changes-and-rehearsal-in-5928). See [the 25 new field and show tools](Docs/Standalone.md#field-and-show-tools-in-5929) and [practice checks](Docs/Roadmap-5.9.28.md).

[Connect multiple operators, scan QR codes and run the financial workflow](Docs/Standalone.md#team-operations-in-5927) or [review proposed improvements by department](Docs/NextImprovements.md).

**[Start the interactive tutorial](https://veevee35.github.io/Event-Production-Planner/)** · [Practice shows](https://veevee35.github.io/Event-Production-Planner/practice.html) · [Keyboard shortcuts](https://veevee35.github.io/Event-Production-Planner/shortcuts.html)

Press **Ctrl+K** in the viewer to find a tool. **Build > Crew packets and labels** links cable ends, tasks and case scans to an issued revision. **Build > Design checks** opens sightlines, clearance, processor, delay and load tools. Before rehearsing, review **Outputs** in the main window. Camera control supports two local XInput operators and the timeline retains earlier movement takes.

Build a 120-seat conference in 34 lessons, from seating and stage decks through lighting, video, PA, cable schedules, power, truck packing, show playback and blocking. Try a video cut, change house light levels and calculate an LED canvas directly in your browser.

## Set up custom seating

In **Advanced start > Room** or **Edit show**, choose **Custom seating** to start without the generated rows. In the viewer, open **Quick tools > Custom seating** to pick a room surface or mark two corners, preview a section and place individual furniture. [Follow the illustrated seating guide](https://veevee35.github.io/Event-Production-Planner/seating.html).

## Install or upgrade on Windows

Get the [Windows installer and checksum](https://veevee35.github.io/Event-Production-Planner/#downloads) once both files are public. If the guide shows **Windows releases**, use the latest published release that includes both files. Save your show and close the app. Setup blocks the upgrade while the app is in use. Run the MSI again under the same account, choose **Upgrade** and reopen the planner from Start.

See [release notes](Releases), [house lighting and zones](Docs/Standalone.md#set-house-lights-by-zone) and [the Windows release checklist](Docs/WindowsRelease.md). Source checkouts require Git LFS and a local build.

## Record stage blocking

Choose **Timeline > + Character**, give the performer a name and click **Enter Blocking**. Walk with WASD and the mouse or both controller sticks. Press **R** or gamepad **A** to start and stop a take. Press **Esc** or gamepad **B** to return to the timeline. Each character has a separate row. [Rehearse a walk-on](https://veevee35.github.io/Event-Production-Planner/blocking.html).

Press **F** or click the **right stick** for Free cam. The performer holds position while you fly with WASD or the left stick, aim with the mouse or right stick, and change height with Q/E or LB/RB. Press **C** or click the **left stick** to lock the shot and control the performer. Press it again to reframe, or press **F** or the right stick to return to Follow.

## Monitor every camera

Open **Video > Multiview** or choose **Multiview** in the switcher. Drag its tab to a second monitor to keep every camera feed visible. Red **PGM** and green **PVW** identify Program and Preview. Drag one tile onto another to swap positions. **Reset layout** restores input order. Save the show to keep your layout.

In **Video > Camera control**, choose **Control camera**. Click an available feed in **Multiview** to control it immediately. The **CTRL** badge follows your selection without changing Program or Preview. In either page, press **D-pad Up** for the next camera or **D-pad Down** for the previous one. The controller follows tile order, skips locked or unavailable cameras and wraps at either end. Finish a recording with **Keep move** or **Cancel** before changing cameras.

## Record a camera move

Pause **Timeline**, set the playhead and open **Video > Camera control**. Drag the tab to another monitor to keep camera control visible while switching inputs. Pick a virtual camera and choose **Control camera**. The right stick pans and tilts. Left stick up/down controls zoom and left/right controls iris. LT focuses nearer and RT farther. Click the right stick (R3) to toggle continuous autofocus on the center of the shot. Either trigger returns to manual focus. The timeline records the resulting focus distances.

Move one control, then tap **LB** to slow it down or **RB** to speed it up. Four taps halve or double its sensitivity. The highlighted slider shows the current percentage. Each of the five sliders adjusts independently down to 0.01%.

Click **Record move**, then **Keep move** or **Cancel**. Recording plays the show, including armed cues. Review the camera row under **Characters + cameras** and save the event. [Camera walkthrough](https://veevee35.github.io/Event-Production-Planner/switcher.html).

Use **Settings** on the top bar to change the project, graphics, viewer, Blocking, camera controls, keybinds and show control. Choose **Apply & close** to keep your changes.

## Run a show on one timeline

Open **Timeline** to line up local audio, lighting scenes, switcher actions and outgoing MIDI. Use **MIDI setup** to learn a pad for a cue, follow incoming timecode or send triggers to a graphics application. The event stores file paths and MIDI mappings. Ports open disarmed. [Try the timeline lesson](https://veevee35.github.io/Event-Production-Planner/timeline.html).

## Blind lighting edits

Select **Blind edit** in the Light console to hold the current lighting output while you work in 3D. Use **Scenes** to capture a new look or replace an existing one. **Exit Blind** returns to the held output and runs the saved delay and fade for any live scene you updated. [Follow the scene tutorial](https://veevee35.github.io/Event-Production-Planner/scenes.html).

## Edit the current show

Choose **Edit show** to return to the builder. Use **New event** for a separate project. Drag the app title to move the window. Minimize, maximize or restore, and close are in the top right. **Present** hides the design controls. Press **Esc** to return.

Calculate directly in a numeric field. Enter `(8 + 4) * 2` for 24, `+=4` to add four to the current value, or `/=2` to halve it. See [calculations and show setup](Docs/Standalone.md#edit-a-show).

## Custom fixtures and mixed faders in 5.9.10

Move a mixed slider from its center to adjust the group by a common offset. Each light stops at its own limit. Direct entry and swatches set an absolute value. Move back to the center during the drag to restore the original values.

In the light inspector or Light console, open **SVG gobos and color tuning**. Enter an inclusive 0–255 range on the primary wheel, then choose **Import SVG gobo**. Choose **Export custom fixtures** to send the selected profiles to another planner. In **Choose a light**, use **Import custom fixtures** to place a tuned catalog fixture at a free address. See [the lighting guide](Docs/Standalone.md) for file formats and output behavior.

## Cable paths and lighting in 5.9.9

- Follow automatic routes around the room perimeter. Each camera gets a separate SDI and power run.
- Open **Show planner > Cable paths > Cable colors** to filter by department and cable type. With cables visible in 3D, Ctrl-click repeatedly to cycle through overlapping runs.
- Choose **LED walls** on **Cable paths** to plan a NovaStar processor, FOH fiber or multi-Cat trunks, per-port data chains and per-panel power jumpers. [Check a wall from FOH to the last cabinet](Docs/Standalone.md#route-an-led-wall).
- Check a projected gobo from up to 500 ft (152.4 m) away. The distance runs from the viewer to the lit surface. Fixture throw stays separate.

## Workspace and video in 5.9.8

- Right-click a tab to create a group. Drag a tab onto the group name to add it, then click the name to collapse or restore the group. Reordering shows the tab under the pointer and opens a gap where it will land.
- The Light console has **Downstage**, **Upstage**, **Uplights** and **Patch**. Use the 512-channel map to add a fixture or move a selection. Both the console and patch editor include the **Lighting** menu.
- The standard conference podium uses the supplied SketchUp geometry.
- In **Video switcher / Inputs**, choose **Start NDI** to send Program at 1080p30 without audio. Closing the tab leaves the sender active. Choose **Stop NDI** when finished.

For future native builds, see [macOS and Linux packaging](Docs/DesktopBuilds.md). Those targets still need native validation.

## Windows standalone for Unreal Engine 5.9

Run **Start-Event-Production-Planner.cmd** from the project folder after building. Choose Conference, Concert, Worship or Banquet, enter the guest count and click **Build event**. Leave the room and stage dimensions blank for an automatic layout. Try **Audience**, **Top** and **Present**, then save a named `.tsav` project. See the [standalone guide](Docs/Standalone.md) for a first show, editing, recovery and checks.

The Development package launches from `Saved/Packages/TSAV59Live/Windows/Event Production Planner.exe`. For another Windows PC with DirectX 12 and Shader Model 6 support, copy the entire `Windows` folder. Keep `ShowFixtures`, `Engine`, `ShowPlanner`, `TSAVModelTools`, `FixtureReview` and the game files together. The editor can stay closed.

## Lighting playback

**Advanced start > Lighting** searches every light in the fixture catalog. Open **Quick tools > Light console** to select fixtures, save named groups, set attributes and program effects. Click to toggle fixtures. Ctrl-click to select just one, then Shift-click another fixture to select the range. Open **Light show > Scene stacks** to assign fixtures and run independent looks. The [show guide](Docs/Scene-Stack.html) walks through the supplied practice event.

**Lighting > Art-Net output** connects to manually specified IPv4 nodes on a dedicated lighting network. Review [connection and blackout behavior](Docs/Start-Here.html#artnet) before enabling it. Direct output starts disconnected and requires a checked patch. The package tests use a loopback-only receiver.

## Production planning

Choose **Feet / lb** or **Metric** when you start, or switch with **Units** on the room toolbar. This preference carries across launches, projects, the inspector and all Show planner departments. Changing it preserves the size and weight of every item. Model imports still need the source file's original units.

1. **Lay out the room.** Choose from 12 layouts for 1 to 20,000 guests, indoors or outdoors. Use **Stage** for decks, stairs and skirting. New shows start with a clear background. Under **Drape**, add ground-supported or flown pipe and drape in your chosen color and height. **FOH** adds an optional platform with adjustable width, depth, height and skirting.
2. **Choose equipment.** In **Advanced start**, configure audio, lighting, Global Truss F34 and video. Set the LED cabinet size, resolution and power. Tower and flown walls include an F34 header. Each occupied column gets a fly bar, a shackle and a steel-core GAC Flex sling. Ground support is a layout preview. Use **Models** to import a venue or stage asset. Under **Audio**, use **Set each cabinet angle** for flown arrays. Front fills sit on the deck. Adjusting stage height carries equipment resting on it.
3. **Arrange your windows.** Select an object to open a tab. Drag a tab along its bar to reorder it, onto another window’s bar to move it, or away from the bars to open a new window. Use **Tabs** to choose a destination by name. Each window can mix inspectors, consoles and Show planner departments. In the 3D view, Shift-click or Ctrl-click to add or remove objects. To aim several lights, drag a box around them from open space, choose **Aim** with the light count and click one target in the room. Use **+ Quick tools** in the same window to add equipment, adjust lights, export the patch or start a cable run.
4. **Connect the equipment.** Choose **Cable paths in 3D**, a cable type and **Daisy chain**. Select **Start in 3D**, click the source, then each destination. Shift-click places a bend during routing. Press Enter to finish. Set custom connectors and review each lead in the [top-down cable plan](Docs/Standalone.md#route-cables-in-3d).
5. **Prepare the load-out.** Drag **Show planner** to another screen. Review cable pulls, inventory shortages, PA weights, truss pick loads, LED circuits, power distribution and truck packing. Power chain estimates use entered ratings and limits. Patch breakers separately. Wait for sync before saving the event.

The planner runs in a workspace tab using the packaged WebBrowser module and a loopback-only connection. The Windows packaging script publishes `Build/ShowPlanner` and the operator guides. `Build/Publish-TSAVPlanning.ps1` rebuilds the model converter. Test model parsing with `python Build/TSAVModelTools/TestModels.py`. See [Build and check](Docs/Standalone.md#build-and-check) and the [planner contract and tests](Build/ShowPlannerTests/CONTRACT.md).

## Native show tools

Launch **Start-Event-Production-Planner-Editor.cmd** for the Unreal Editor workflow with SuperStage disabled. In the **Event Production Planner** section of the **Tools** menu, choose **Lighting Console** to place and patch individual fixtures. Its **Open Lighting Show** button opens the shared programmer and playback console. In the standalone application, use **Lighting > Light console** for fixture control and **Lighting > Light show** for playback.

Native additions include groups, scoped presets, tracking cues, independent executors, fades, effects, timecode/timeline transport, output recording, optics, matrix cells, image pixel mapping, DMX connection setup, fixture arrays, GDTF/MVR fixture-rig interchange, parametric scenery/machinery, and ILDA laser preview. They join project persistence and runtime undo. See the [operator guide and supported formats](Docs/TSAV_NATIVE_FEATURES.md), including remaining limitations. Full vendor feature parity is not complete.

After compiling the editor, run `Build/Test-TSAVLighting.ps1`. Add `-Render` for panel and optics captures. Create an updated standalone executable with `Build/Package-TSAVPreVis.ps1 -Configuration Development`. Archived builds do not update automatically.

Run `Build/Test-TSAVPackage.ps1 -Render` to check saved projects, undo, camera routing, LED walls, event generation and the complete lighting catalog in isolated sessions. It records event screenshots and a searchable fixture gallery under `Saved/NativePackageReview`.

## Optional SuperStage editor integration

The Windows app needs neither Unreal Editor nor SuperStage. Use UE 5.9 for standard development and packaging. Keep UE 5.8 only for the separate SuperStage 26H2.6 editor workflow. On first use, build the isolated project with `Build/Start-TSAVSuperStage.ps1 -Build`. The [pre-show checklist](https://veevee35.github.io/Event-Production-Planner/pre-show.html) uses the built-in Windows tools.

Launch **Start-Event-Production-Planner-SuperStage.cmd** to open Event Production Planner in Unreal Editor with the complete locally installed SuperStage 26H2.6 suite. **Tools > SuperStage** exposes its registered panels and content library alongside the native tools. Activate licensed features through SuperStage's own sign-in panel. See [setup, validation, and runtime limitations](Docs/SUPERSTAGE_INTEGRATION.md).

The supplied archive contains editor binaries without C++ build rules or standalone libraries. The launcher enables it at editor startup. Standard builds of Event Production Planner keep it disabled. A vendor runtime SDK is required to include SuperStage in the standalone executable. Restore the local vendor files with `Build/Install-SuperStage.ps1 -ArchivePath <archive>`.

## Event Production Planner shortcuts

Drag selected objects on the floor and use the blue arrow to change height. Turn the wheel to zoom from a fixed viewpoint. Middle-drag to pan and Alt + left-drag to orbit. Home frames the room, F focuses a selection and Escape returns from presentation.

| Action | Shortcut |
| --- | --- |
| Move, rotate or scale | W, E or R |
| Switch local and world axes | X |
| Add or remove a 3D object from the selection | Shift-click or Ctrl-click |
| Cycle through overlapping cable runs in 3D | Ctrl-click the same spot |
| Select only one fixture in the Light console | Ctrl-click the fixture |
| Select lights in a box | Left drag from open space. Shift-drag adds, Ctrl-drag toggles and Esc cancels. |
| Undo or redo | Ctrl+Z or Ctrl+Y |
| Duplicate, delete or insert a cube | Ctrl+D, Delete or Insert |
| Save, save a copy or open | Ctrl+S, Ctrl+Shift+S or Ctrl+O |
| Fine zoom or reset the lens in place | Shift + wheel or Ctrl+0 |
| Fly the design camera | Hold right mouse and use WASD, Q and E. Scroll with right mouse held to adjust speed. |

Use `Build/Package-TSAVPreVis.ps1 -Configuration Development` for the standalone review build. The packaging script cooks the application map and excludes editor authoring plugins.

## Camera and video switcher editor tools

Open **Tools > Camera Tool** in Unreal Editor to name a camera input, choose its output resolution and lens, mark it as fixed or PTZ, and create it from the current editor view. Its rendered feed is automatically registered with every video switcher in the level and appears as a routable camera source. Open **Tools > Camera Controller** to assign up to four project cameras to independent control banks. Every numeric pan, tilt, zoom, iris, focus, gain, world-position, VISCA port, and movement-speed setting provides both a visible slider and a typeable value. Sliders update the Unreal camera continuously while dragged. VISCA-enabled banks send rate-limited live commands during the move and a final exact command on release. Typed values and connection fields apply automatically when committed, so the Apply buttons are not required. Open **Tools > Screen Control** to select any LED wall or panel and edit its name, brightness, canvas start X/Y, world location, and rotation from one panel. Open **Tools > Video Switcher** to create or select a switcher, discover current level cameras, Media Source assets, and visible NDI senders, and route them directly to Program, Preview, Aux 1, or Aux 2. Its **Video Wall Outputs** matrix discovers every media-capable LED wall or panel in the current level, shows the source currently reaching it, and assigns the wall to any switcher bus or back to its direct Media Source. The switcher panel also provides Cut, Auto, actor properties, and an optional manual stream/NDI source field.

## LED and NDI builder

The project includes reusable LED panel definitions, panels and wall builders in the `TSAVLEDTools` plugin. Open **Tools > LED Wall Builder** for the guided panel, wall, canvas, and NDI workflow. Open `/Game/TSAV/Levels/LED_Canvas_Configurator` for a ready-made level containing a center LED wall, two standalone panels, lighting, a floor, and a preview camera.

Panel definitions store real-world cabinet dimensions and native pixel resolution. The wall links that cabinet into rows and columns, calculates total screen resolution, generates serpentine cabinet topology records, and lets you position individual cabinets or groups in pixels on a custom input raster. In **Pixel map + ports**, select a group on the wall or canvas and drag it on the canvas to change which source pixels it displays. Choose **Port mapping**, pick an output and drag across panels in cable order. Each side wall and the stage LED backdrop has its own map. Moving a group preserves its wiring. See [wall mapping and signal order](Docs/Standalone.md#map-an-led-wall). Every column seam and row seam can bend from -90° to +90° in 0.5° steps, including simultaneous two-axis curvature and 90° under-folds for isolated enabled runs. Each column can also enable two independent signed circular arc sweeps inside every panel, each adjustable from -90° to +90° in 0.5° steps. The left half changes the outgoing wall heading, the right half continues from it, and every following column starts from the resulting connected edge and direction. Positive and negative sweeps curve in opposite directions and can form S-curves. Existing radius-based walls migrate to equivalent angles automatically. Consecutive flat-row overrides form centered planar top or bottom surface groups from only their enabled panel footprint while retaining their row-seam orientation and using a seam-only reference path. Empty columns no longer stretch the surface or inherit internal column arcs. Bends use shared video-plane corners so the front image remains watertight, with cabinet clearance and collision behind it. Every cabinet side and exposed outer edge retreats inward and backward at 45° to avoid clipping tightly folded panels. An interactive paint grid supports square, disabled, full corner-to-corner diagonal, and corner-spanning rounded cabinets in all four directions, with click-drag rectangular selection for applying a shape to many panels at once. Rounded edge radius accepts arbitrary values from 0.5 m upward with up to ten decimal places. Disabled cells are removed from geometry and signal linking so irregular wall silhouettes can be built. The editor tool also includes a live canvas preview, overflow validation, an NDI/Media Source picker, Rectangle RGB, Round RGB, and Round Linear physical subpixel simulations, and buttons to create a new wall or update the selected one. In the standalone switcher, **External sources** lists NDI senders and local Windows Spout senders. Choose **+ Add** to patch a feed, then preview it. Manual URLs remain available.

## GDTF and DMX fixture builder

Open **Tools > GDTF DMX Fixture Builder** to import a `.gdtf` definition. When the GDTF contains glTF/GLB model resources, the tool extracts them from the archive, imports the referenced meshes, assigns the base, yoke, head, and lens, scales each part to its declared GDTF dimensions, and assembles it from the GDTF geometry transforms. FBX, OBJ, glTF, and GLB can still be imported manually when the GDTF has no compatible embedded model. The tool creates the Unreal DMX fixture type, library, patch, and a functioning fixture actor with configurable model scale and rotation, pan/tilt pivots and limits, movement speed, beam orientation, zoom, color, dimmer, and live preview values.

Use **Tools > Build Complete GDTF Fixture Library** to rebuild `/Game/TSAV/Fixtures/DMX/DMX_TSAV_AllFixtures` and the runtime fixture catalog from every GDTF under `/Game/DMX/GDTF_Fixtures`. The batch imports glTF/GLB resources as combined static fixture parts, converts legacy embedded 3DS geometry to combined static meshes, and supplies dimensioned GDTF primitive parts when a profile has no authored model. It also allocates non-overlapping patches across as many universes as required and validates every model reference, patch footprint, pan/tilt response, dimmer/color/zoom beam response, and mesh bounds. In the standalone application, choose **Lighting > Add DMX Fixture** to search the generated catalog by manufacturer, fixture, mode, or revision and create the selected articulated, patched fixture.

See `Plugins/TSAVLEDTools/README.md` for the short workflow.

## Standalone show controls

Try **Open > Try lighting show** to rehearse five stored scenes in a protected copy. See [Scene-Stack.html](Docs/Scene-Stack.html) for capturing looks, recalling stored positions, timing and manual changes. For coverage, select a speaker and choose **Aim and check PA coverage** or go to **Show planner > PA coverage**.

The additional GDTF pack is built with **Plugins/TSAVLEDTools/Scripts/BuildShowFixtures.py** and checked with **ValidateShowFixtures.py**. Keep all three generated **Build/ShowFixtures** files together. Publish using **Build/Publish-TSAVPlanning.ps1**. Regenerate the fixture gallery with **Build/Test-TSAVPackage.ps1 -Suite Fixtures -Render** after changing models or the profile order. User-provided GDTF archives and the MAPP 3D installation stay outside the Windows distribution.
