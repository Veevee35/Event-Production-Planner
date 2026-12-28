# Crew intercom

See [Crew channels in 6.3](Intercom63.md) for listening recovery, adaptive audio, program inputs, IFB, matrix access, tally and activity. Verify Talk and reopen your microphone manually after an interruption.

The crew panel works on the Operations desk and the field page. Use a separate key for each operator. Administrator and planner accounts can manage assignments. Technicians and warehouse staff need an assigned booking and a published field guide. Client keys have no crew access. Update the server and all desks together and reload field pages.

## Set up a headset

1. Open the booking and choose **Crew channels > Join > Audio setup**. Select **Refresh devices** and pick your mic and headset. Grant mic permission when prompted. Some browsers expose the names only after a first use. Leave voice before switching devices.
2. Entries marked **Windows** use the native microphone bridge. Confirm the requested device name in the prompt. Use the system audio settings if the browser does not offer output selection. Check both ears before a show.
3. Start at 40 ms of playback buffering. Try 20 ms on a quiet wired network, or increase up to 100 ms if arrival times vary. A larger buffer delays the first sound. It cannot restore missing packets.
4. Echo cancellation, noise suppression and automatic gain start enabled. The browser requests the corresponding capture settings. Devices and browsers can differ. Native Windows capture uses a local single-reflection echo estimate, a low-level noise gate and automatic gain. Use closed headphones and rehearse with nearby operators.
5. Choose **Join voice**, select Listen and Talk channels and then **Enable mic**. Leave the mic closed until you check the destinations. An open mic stays live when the panel is minimized. A reconnect never opens the microphone.

**Opus if supported** uses a 24 kb/s speech target for 20 ms frames when the sender and all visible group members can use WebCodecs. Private calls check the other caller. Every connection accepts uncompressed fallback, and **PCM only** forces 256 kb/s mono 16 kHz outgoing PCM. A PCM-only sender with codec support can still receive Opus. Plan capacity for the fallback rate. A 15-user room sending to everyone can require about 54.1 Mb/s outbound on the host before network overhead.

## Mix and call the crew

**Channel mixer** applies to the selected Listen channels on this headset. Volume ranges from 0% to 150%. Pan each channel between left and right or center it. **Mute** silences one strip. **Solo** restricts listening to the soloed strips. Mute takes precedence. A shared speaker is heard once at the loudest eligible setting. At equal volume the first matching strip controls the pan. The final limiter scales both ears together. Mixer choices do not change Talk destinations.

Administrators and planners can use priority talk. To give a field operator that capability, open **Manage > Assign crew**, select the account, enable **Allow priority talk** and choose **Save assignment**. The server verifies permission each time. With the microphone enabled and closed, hold **Hold priority** to call your selected channels. Listeners who can hear you get the other group voices at 20% during the call. Releasing the key restores their normal mix. Priority cannot open a muted channel or interrupt a private call by itself.

## Detach a beltpack

![A priority call from the detached beltpack](Guide/Beltpack.png)

Choose **Detach beltpack** after joining voice. Allow the pop-up on this server if the browser asks. Place it on the operator screen. Green Listen keys and orange Talk keys show the selected channels. The top bar changes color while transmitting. Use **Hold to talk** for a short cue, **Open mic** for a conversation and **Mute mic** when finished. Verify the Talk selections before going live. Changing an orange key with the mic open changes the destinations immediately.

The beltpack has no account key, audio device or independent server session. The original window owns the microphone and audio connection. Keep it open and visible. Detaching, docking, closing or losing contact with the beltpack releases the mic. Minimized or sleeping windows may suspend browser activity. Keep the main panel available as a fallback. Enable the microphone there before using the beltpack.

## Whisper while monitoring a cue

On Windows, choose **Crew channels > Join > Join voice** and **Enable mic**. Both people need a shared channel assignment and **Receive Whispers** enabled. Hold a name under **Whisper**. On EPP Crew for Android use **Beltpack > Whisper** and hold the key beside the person. Only the selected person hears you. Both stations keep their usual channel mix. The recipient can use your Whisper key to answer privately. Ordinary talk still goes to crew.

Double-click or double-tap to latch and press once more to mute. On Windows, Space holds the focused key and Enter toggles it. Release, loss of access or disconnection leaves the sending mic off. Check the destination before reopening the crew mic. Program inputs and external bridges cannot Whisper.

Under **Manage > Assign crew**, save **Allow starting Whispers and private calls** for each operator. This covers ringing invitations and temporary group invitations too. Revocation stops private voice initiated by the operator, while still allowing incoming audio and direct text. New phone keys require an explicit grant when pairing. Turning off **Receive Whispers** at a station disables Whisper in both directions there.

## Start a ringing conversation

In **Direct**, select an online person with at least one shared channel assignment. Choose **Private call**. The caller leaves group audio. The person receiving the invitation leaves group audio only on **Accept**. Both microphones start off. Each person can choose **Enable mic** when ready.

Crew monitoring starts off for every private call. Check **Listen to crew at 25%** and open **Monitor channels** to choose departments. Your existing mixer settings apply before the reduction. Ask a third person to call a test cue. Only the caller who enabled monitoring hears the additional cue. Crew channels never receive the private mic. **End** returns both people to text with microphones off. Rejoin voice explicitly. A lost connection or removal of the last shared assignment ends the call.

## Test coverage and field checks

From the source root, use Python 3.10 or newer and Node 22 or newer. The browser checks require Playwright with Chromium installed. They launch a temporary loopback server with synthetic accounts and test audio only.

```text
python -B Build/ShowServer/test_channels.py
node --test Build/ShowServer/test_channel_audio.cjs Build/ShowServer/test_desktop_mic.cjs
node Build/ShowServer/test_channels_browser.cjs
node Build/ShowServer/test_channel_codecs.cjs
```

The mixed test uses 15 Chromium pages on overlapping channels, with five PCM and ten Opus senders. For an extracted deployment kit, set PLANNER_TEST_KIT to its directory. The test compares frame counts and content at all listeners and checks for decoded playback. It cannot measure headset latency or guarantee coverage at a venue.

Before use, test an actual Windows headset and a field phone. Confirm microphone input, stereo output, hot mic indication, release after closing the beltpack, priority ducking, private call isolation, reconnection and access withdrawal. Reserve a second communication path for network or server outages.
