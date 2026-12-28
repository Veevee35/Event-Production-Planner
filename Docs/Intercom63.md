# Crew channels in 6.3

Use a shared booking on the matching Production Server. Join **Crew channels** on the desk or in the crew portal. Confirm the booking and the operator before sending audio. Use headphones, start with the listening level low and check with the other end before going live. Use separate accounts for a director, a program source and each operator.

## Recover after a connection drop

Under **Audio setup**, select the headset, input, audio mode and buffer. Leave **Rejoin audio** on if the station should return to listening after a temporary network interruption. After **Join voice**, set Listen and Talk separately and check the return path. Rejoin retains the local mix and valid assignments in this page. A lost connection stops transmission. When the station can authenticate again, check the connection, routing and meters, then use **Enable mic** and deliberately reopen talk.

Rejoin does not reopen a microphone, a program input, IFB or a Whisper call. Leaving, reloading the page, losing authorization or replacing the connection from another device may require a fresh join. Reconnect a detached beltpack or USB controller as needed. If the browser blocks playback, join voice from the page. Check the selected audio device again after a hardware change.

**Adaptive network** monitors round trip, jitter and dropped packets. It increases the effective buffer in 20 ms steps up to 100 ms. Your Buffer choice is the minimum. When Opus is in use the sender can lower its target from 24 through 20 and 16 to 12 kb/s. Stations without compatible Opus support use PCM. The adaptive profile also lets background synchronization wait longer during active voice. The Constrained profile can double that interval. Improvement requires three consecutive better samples per step. Turning adaptation off returns to the selected settings.

Check **Line check & diagnostics** during a rehearsal with the intended devices, simultaneous callers and feeds. Compare round trip, jitter and drops as people join. Persistent warnings, gaps or distortion need investigation on the venue network. Recovery time depends on outage detection, authentication and browser audio permissions.

## Review crew access

An administrator or planner opens **Manage > Intercom matrix**. A check grants voice and text access and a dash means no access. **L** marks listening, **T** marks transmission and a dot marks priority permission. Activity reflects the channels the viewer may see. **No presence** can also mean that a station shares no visible channels with you.

Select a cell to change access. An **Auto** row includes future channels until edited into an explicit list. Review the highlighted rows and the resulting assignments, then select **Apply changes**, or use **Reset** to discard the edits. If another manager changed the plan, refresh and review it again. Use **Assign crew** to restore automatic access or grant **Allow priority talk**. Operators keep control of their own microphones.

## Supply and monitor a program feed

1. On a dedicated station, use an administrator, planner or operator with **Allow priority talk**. Choose the source under **Audio setup** before joining voice. For a mixer input use a separate mix that excludes any audio returned to that mixer. Check gain and disable automatic processing if it interferes with the feed.
2. Open **Program feeds & IFB > Supply a program feed**. Set **Feed name** and **Audience**. Choose **Use this input as a feed**, then **Join voice**, **Enable mic** and **Open mic**. Verify the feed name and audience with a listener. Crew talk and Whisper are unavailable while supplying a feed.
3. At a receiving station assigned to that channel, join voice and check the feed in **My monitors**. Set its level independently from 0 to 125%. It starts at 65%. Channel listening alone does not subscribe to a feed. **Mute sound** also silences program audio.
4. To change the source or audience, close the mic and clear the feed option first. Check the new routing before enabling the input again. Use a separate source station per feed. The software allows up to 32 subscriptions per listener. These are 16 kHz mono confidence feeds for crew use. Check capacity with the actual show mix.

## Interrupt one operator with IFB

The receiving operator joins voice, unmutes sound and enables **Receive director IFB**. The sender needs priority permission and a channel shared with the recipient. Join voice, enable the mic and leave it closed. Select the named recipient. Hold **Hold IFB** while speaking, then release. A hold ends after at most 30 seconds. The operator hears a one-way interruption and their program level drops to 20% of the previous setting until the interruption ends. Other listeners keep their usual program level.

IFB does not open a return mic or silence ordinary crew talk. Use **Private call** for a two-way ringing conversation. End a private call before starting IFB. An external intercom bridge cannot take IFB. Confirm the headset prevents the interruption from feeding back into any open mic.

## Follow camera tally

Use one publishing manager per booking. Under **Camera tally**, leave **Tally source** on **Show caller** for supported live program and preview labels. For a rehearsal use **Manual**, enter both labels and choose **Send tally**. **Swap & send** exchanges the labels. Choose **Off** to stop publishing. Manual changes only affect displays.

Each camera operator must share an assigned channel with that manager. Enter the corresponding source label under **My camera**, such as **Camera 2**. The label is stored on this station for this booking and account. Red **PROGRAM** means on air. Green **PREVIEW** means next. **Standby** means a current tally names other sources. **No tally** means no current signal, including after five seconds without updates. Verify transitions against the switcher before relying on them.

The detached beltpack mirrors the indication. In **Stream Deck & shortcuts**, assign **Camera tally** to a key to show the state on the virtual pad or a supported controller. It is a display key.

## Follow the conversation

Open **Comms activity** for current crew transmissions, elapsed time, your missed incoming private calls and unread direct messages. Set **Warn after** for long transmissions. The warning leaves the mic open. Use **Text** to read or reply, **Call back** for an available caller or **Clear** to dismiss a missed call. **Recent channel activity** lists up to 24 visible channel transitions in this session. It contains no recordings, private call audio or message bodies. Missed calls cover invitations received while connected. The panel clears when you leave the session.
