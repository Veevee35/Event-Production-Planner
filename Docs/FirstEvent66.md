# Your first event • A 500-seat corporate opening

Save your work and start with an empty project. Choose **First event** on the Windows event builder or **Build > First event**. Stop live outputs first. The exercise uses local previews and locks external outputs for the session. Review output settings before returning to a live show.

## Follow the highlights in Advanced start

The amber frame points to the controls to use. **Next** checks your settings. **Back** keeps your edits. **Skip** fills in the example for this step. Choose **Return** if you explored a different tab.

1. Choose **Advanced start**, **Conference** and **Theater**. Enter a name and change **Guests** to **500**. Watch the plan on the right.
2. Enable **Customize seating blocks**. Use 10 across per block, 10 rows and 5 ft (1.524 m) aisles. Leave room dimensions blank for automatic sizing. Keep lights, side screens and audio on.
3. Set the stage to 40 × 20 ft (12.192 × 6.096 m) with automatic height. Include the drape. Use a 16 × 8 LED backdrop with 50 cm cabinets. Leave a 106 cm inset for the entrance path. Use Aux 1 for this wall.
4. Choose your speaker system. Set both side screens to LED and use two cameras. The wide camera follows the entrance. The second frames the lectern.
5. Use 7 front lights, 6 rear lights and 16 perimeter uplights. Keep F34 truss, choose Rear center for the mix desk and enable **Show seated guests**. Review the layout and click **Build event**.

![The audience size updates the floor plan](Guide/Guests67.png)

## Walk the room

1. Use **Overhead** to trace the aisles. Choose **Sit in the audience** to see the stage from the floor.
2. Choose **Preview the host in place**. Look for the microphone and the host’s final position.
3. Choose **Screen IDs**. Look for Program on the side walls and Aux 1 on the backdrop. Use **LED port maps** to follow a cable from the first cabinet. Choose **Restore show picture**.
4. Try **Indigo**, **Amber** or **Teal** for preshow. Choose **Guide me in Light Show**.

## Program the entrance in Light Show

1. Play **01 Doors open**. Turn on **Edit mode** and click **Edit** beside **02 Walk-on chase**.
2. Pick **Aqua + violet** or **Gold + pink**. Keep **120 BPM** to match the track. Enable **Sweep** to move the rear beams. **Save chase and play** previews the lighting alone. A wave runs across the rear lights and around the room. The front lights keep the presenter visible.
3. Play **03 Speaker special**. Check that the movement stops and the speaker is lit. Continue to the switcher.

![Choose colors, tempo and sweep on scene 02](Guide/Chase67.png)

## Route and cut in the video switcher

1. Under **Screens**, send **PGM** (Program) to the left and right walls. Send **AUX 1** to the backdrop. This keeps the background graphic behind the host even as cameras change.
2. Under **Inputs**, send the stage background to **AUX 1** and **PGM**. Check the red Program monitor and choose **Store at 0 s**.
3. Select **PVW** (Preview) for Camera 1. Check the wide shot in the green monitor, click **CUT** and verify Program. Choose **Store at 4 s**.
4. Preview Camera 2. Check the microphone and headroom, click **CUT** and choose **Store at 16 s**.
5. In the room, use **Play entrance** for the walk alone. Use **Play opening** for the full rehearsal. **Hide** leaves playback running. **Exit** closes the guide and keeps the project.

![Take the wide shot on the switcher](Guide/Switcher67.png)

## Call the show

| Time | What the host does | Lighting | Side screens | Audio |
| --- | --- | --- | --- | --- |
| 0 s | Waits behind the set | Welcome scene | Holding picture | Quiet |
| 4 s | Enters from audience left | Walk-on chase | Camera 1 wide | 12-second rock instrumental starts |
| 10 s | Greets the audience | Walk-on chase | Camera 1 wide | Music continues |
| 16 s | Stops at the lectern | Speaker look | Camera 2 tight | Music ends |
| 20 s | Holds the mark | Speaker look | Camera 2 tight | Guide pauses |

The 10-second mark is a viewing shortcut. The three lighting cues, three Program cuts and one audio cue run on the same timeline as the host. Static marks recall a completed look silently. Play from the top to hear the music and see the transitions.

![Opening rehearsal in the Windows app](Guide/Opening66.png)

![Camera 2 on the host at the lectern](Guide/Podium66.png)

Use **Save a copy** to name the project. To rehearse later, open the saved show, then choose **Build > First event** and **Resume this room**. Use **Timeline** to edit cues. The bundled walk-on file reconnects when moved between installations of this version.

## Check a screen or all screens

Open **Video switcher > Screens > Test patterns**. Choose **Show here** for one destination or **Show on all** for the room. Finish with **Restore here** or **Restore all** and verify the live picture.

| What you want to check | Pattern choices |
| --- | --- |
| Destination and signal order | Screen ID + route, LED port map, Cabinet IDs, Orientation |
| Scaling and crop | Alignment grid, 5 / 10% safe areas, Checkerboard, Fine lines |
| Color and contrast | Color bars, Grayscale steps, Grayscale ramp, RGB ramps, Shadow detail, Highlight detail |
| Stuck pixels and missing channels | White, 50% gray, Black, Red, Green, Blue, Cyan, Magenta, Yellow |

![Individual IDs on the stage backdrop and side walls](Guide/Ids66.png)

![Port maps on the three walls](Guide/Patterns66.png)

On an LED map, **U** identifies the processor unit, **P** the local port and **#** the cabinet along that cable. Start at the gold marker and follow the arrows. Isolate a port to compare the planned order against an actual cable. Export a PNG for the LED crew under **Projects/Test patterns**.

![Follow the white arrows from the gold marker at the top right](Guide/Processor66.png)

The diagrams use the saved cable plan or an automatic layout. To change a chain, restore the show picture and open the LED wall or backdrop editor. Choose **Pixel map + ports** and then **Port mapping**. Select an output and drag across the cabinets in cable order. Choose **Apply** and **Update wall**, then preview and regenerate existing runs in **Cable paths**. Compare the test pattern with your plan. Configure the physical processor separately.

[View the combined editor](Guide/PortMap.png).
