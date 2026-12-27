# Intercom controls in 6.2.0

Update the server, desks and field pages together. Use separate accounts for the director, departments and any external return. Open **Crew channels** on the shared booking. Set up accounts and channels as described in the [intercom guide](https://github.com/Veevee35/Event-Production-Planner/blob/main/Docs/Intercom.md). For device access, use a compatible browser over HTTPS and grant access only to the intended hardware.

## Line check and call lights

1. Wear headphones. Choose **Audio setup**, set Mic and Headset, and join voice. Enable the mic but leave it muted. Open **Line check & diagnostics**. Speak at show level, watch the meter and reduce input gain if it reaches 0 dBFS.
2. Choose **Test headset for 10 s**. The test plays your mic locally at reduced level. It cannot verify either the server or someone else's return. Stop the test before transmitting.
3. The channel manager chooses **Request crew check**. Speak the test phrase on the intended channels. Online compatible accounts that share a channel can respond **I hear you** or **No audio**. Check the roster for missing operators. A response records the operator's report.
4. For a silent individual alert, select **Direct**, verify the person's name and choose **Call light**. The recipient chooses **Acknowledge**. For a private conversation, use Whisper or send a direct text separately.

**Round trip** measures the server connection. **Jitter** tracks variation in arrival timing. **Relay loss** refers to server queue drops. Uplink drops are counted separately. These readings do not measure IP packet loss or headset-to-headset latency. Compare readings during a busy rehearsal. Check device selection, local routing, network congestion and playback buffer before doors.

## Save different setups for rehearsal and show

- Set Listen and Talk independently for every channel. Set level, solo, mute and pan. Under **My mix presets** enter a name and choose **Save new**. Change a route, choose the preset, then **Review** and **Apply preset**. Recall closes the microphone. Verify both route lists before speaking. Rebuild a preset if a required channel is no longer assigned.
- Under **Manage > Crew assignment presets**, managers can save the booking's channel permissions and priority assignments. Confirm crew identity, channels and the scope of changes before applying. Recheck individual mixes after a reassignment.
- Each preset list holds up to 24 names on this device for this account, booking and browser origin. A saved preset is local. Applying a crew preset changes permissions on the server. Clearing site data removes local presets.

## Map a physical panel

Open **Stream Deck & shortcuts**. Choose one of the 15 key positions and assign a command. Try a momentary Talk key, a channel key and an acknowledgment. With **Shortcuts** enabled, use Ctrl + Alt + Shift with 1 through 0 and Q, W, E, R or T while the window has focus. Check the displayed combination for each position. Whisper and call lights use the selected Direct contact.

For a supported 15-key Stream Deck 2019 or Mk.2, close competing controllers, choose **Connect USB** in a WebHID-capable browser, and select the intended device. Test press, release, mute and display feedback. If the browser lacks USB controls, use shortcuts or on-screen buttons. Recheck the on-screen transmit state following a disconnect.

## Connect an external intercom

Use a dedicated station with an audio interface or virtual driver. Route the external system's output to the input on that station. Its return must exclude the signal the station sends back. Confirm this mix-minus at the external mixer first.

1. Leave voice. Open **External intercom bridge** and choose **Request device access**. In **Audio setup**, select explicit, separate named input and output endpoints. Avoid default devices that may change.
2. Enable **External interface mode**, start with reduced **Send trim**, join voice and select only the required Listen and Talk routes. Open the microphone to send audio. Verify one direction at a time before testing full duplex.
3. Whisper and local loopback are unavailable on the bridge. Use another personal station for private conversations. If devices change, review the endpoints and rejoin. Mute the station and leave voice before changing cables.

The bridge exchanges audio through system devices. It does not implement a proprietary matrix control protocol. Rehearse with actual panels and headsets, confirm the return mix and keep independent backup communications available.
