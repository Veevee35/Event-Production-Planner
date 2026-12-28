# Crew video returns

**Try it offline first.** In the Crew demo, open Monitor. Program and Preview have moving test bars. Choose Camera, select **Use PGM**, then tap **Take preview**. The camera you selected should move from red On air to green Preview. This cut only affects the local demo. Live tally is an independent signal from the booking's director.

## Follow the Windows 3D rehearsal

1. Open or create a booking in **Show operations**. Use **Crew server** to host it and pair each phone, or connect the desk and phones to the same supported production booking. For field users, confirm a field guide is published. See the **Connect EPP Crew** walkthrough in the kit.
2. Open the design containing the camera switcher. If the booking has a saved design link, open that exact project. For an unlinked booking, check the name of the open room before sharing it.
3. In **Crew server**, click **Refresh**, select the **Camera switcher** and choose **Link rehearsal**. Keep Show operations and the room open. Confirm that the frame counter advances. One switcher can publish to a booking at a time.
4. On the phone open **Monitor**. Leave the source boxes blank. **Program** and **Preview** show the switcher outputs. **Camera** shows Program with tally for the camera you select. **Multiview** follows the shared grid. Double-tap a tile to enlarge it and tap **Full grid** to return. Change sources on the Windows switcher to check that pictures and tally follow.
5. Select **Stop rehearsal** on Windows to stop sharing pictures. Changing the booking or project may also stop the return. Link it again when ready. Audio and text use their own connection.

The linked return uses silent JPEG frames. Program and Preview are each 640 × 360. Multiview is 1280 × 720. The desk targets about six updates per second, with actual timing dependent on rendering and network load. Use it for framing and routing checks. Monitor intercom or the separate program audio return for sound. Do not rely on this preview to judge lip sync or frame-accurate cuts.

If **Waiting for rehearsal** persists, confirm the same booking is selected, verify the switcher is ready, and check for an advancing frame count. The standalone practice room and older servers do not supply a 3D return. An external source overrides the linked feed for that view. Clear the address and tap **Apply sources** to follow the rehearsal again.

## Optional external video sources

1. Join the booking and open **Monitor > Video sources**. Enter the trusted HTTPS URL of each available video return. Use direct streams with a certificate valid on this phone. Keep the crew access key out of video addresses. The phone holds the addresses in memory for this session.
2. Choose a format or use Auto. A path ending in `/whep` selects receive-only WebRTC. A `.mp4` path selects a looping video file. Other paths use MJPEG. Tap **Apply sources**.
3. In **Camera**, enter the switcher's exact camera name and tap **Set**. An assigned planner must publish tally to a shared channel. Camera shows the Program return, with the operator's tally in red on air, green in preview, Standby on another source or No tally if updates stop. Tally can work without pictures.
4. In **Multiview**, choose the grid that matches your 16:9 composite. Double-tap a tile to enlarge it and use **Full grid** to reset. The grid selector crops one composite locally. It cannot change the switcher's layout or add camera feeds. The expand icon fills the display, and **Close** restores controls.
5. **Audio off** is the default on each new source. For MP4 or WHEP with embedded audio, use a headset and tap it to enable sound. The level drops to 20% during an IFB interruption. Avoid doubling the same feed through intercom. MJPEG is silent. A separate intercom monitor is available for program confidence audio, with no frame synchronization to MJPEG.
6. To disconnect a feed, open **Video sources**, remove its address and tap **Apply sources**. **Clear** removes all addresses. Changing tabs or hiding the app stops video to conserve bandwidth. Reload a failed stream after restoring the network. Verify motion visually on MJPEG because a stalled feed can hold its last frame.

An external return can come from a video encoder, an existing stream, or one of the optional tools below. WHEP requires an HTTPS endpoint that accepts a complete SDP offer, answers with a 201 SDP response and permits cross-origin requests from `https://appassets.androidplatform.net`. Use a reachable network path to the WebRTC sender. This receiver has no TURN configuration. MP4 and WHEP playback depend on the device's codecs. There is no transmitter control in Monitor.

## Optional motion test on a private LAN

These Python tools run on a separate computer. They require Python 3.10+ with Pillow 9.1 or newer, a TLS certificate and its matching private key. Run them from this directory. In a Python environment without Pillow, install it with `python -m pip install Pillow`. Keep private keys out of the repository. Use the PC's actual private interface and a corresponding HTTPS name trusted by Android. Restrict network access to the intended crew. Both tools stop with Ctrl+C.

```powershell
python -B patterns.py --bind 192.168.10.5 --cert fullchain.pem --key private.pem
```

Replace the example hostname below with the host on the certificate. Enter each URL in the corresponding source field.

| View | Example test feed |
| --- | --- |
| Program | `https://video.example.invalid:8792/program.mjpg` |
| Preview | `https://video.example.invalid:8792/preview.mjpg` |
| Multiview | `https://video.example.invalid:8792/multiview.mjpg` |

Only test bars, a moving marker and a clock go out. No desk or window capture is involved. Test-pattern camera labels and colored edges are illustrative, independent of any live switcher.

## Optional NDI confidence return on Windows

Use an approved, isolated production network with 64-bit Python and an existing NDI 6 Runtime installation at its default Windows location. No NDI binary is included. This tool runs separately from the Android app and the booking server. It only discovers sources after you launch it with **--list** or **--source**.

1. If routing a virtual switcher, enable its NDI Program output in the Windows planner. Confirm you have authorization to relay this picture.
2. Run `python -B ndi_return.py --list` to display visible senders. It exits without opening a stream.
3. Copy one exact sender name into the command below. The placeholder `STAGE (Program)` is an example.

```powershell
python -B ndi_return.py --source "STAGE (Program)" --bind 192.168.10.5 --cert fullchain.pem --key private.pem
```

4. Append the private path printed by the command to your HTTPS hostname and port 8794. Enter that entire URL as the Program source in Crew. Anyone with the link and network access can view the feed while the tool runs. It has no per-account access controls. Do not forward the URL beyond the approved crew. Restarting the tool rotates the path.
5. To monitor an external NDI Preview or composite Multiview, start another instance with that exact source and a different `--port`. Each process receives one sender and encodes one shared, silent MJPEG return up to 960 × 540 at approximately 10 fps. Eight simultaneous viewers per process is a connection limit, not a measured capacity guarantee.

This adapter is for confidence checks. Latency, headset behavior and compatibility with real NDI senders must be checked on the actual show network before use.

## Isolated checks

With Pillow available, `python -B test_video.py` checks motion, exact source selection, stride and color conversion, invalid-frame cleanup and session path rotation using synthetic buffers. With Playwright and Chromium available, `node test-monitor.cjs` checks the layouts, demo and live tally transitions, tile crop, stream validation, a local WebRTC video loop, IFB ducking and cleanup. Neither test subscribes to a live NDI sender.
