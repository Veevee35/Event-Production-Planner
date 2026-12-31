# Planner production server

Run this optional service on a trusted host or two workers with an independent witness. See Resilience.md in the kit for the dashboard, offline recovery, failover and load tests. It stores operations, users, published field packets, client estimates, reports and review history in SQLite. Local Operations and Windows file shares continue to work independently. Use the same Planner release on each desk.

## Upgrade to 6.10.1

- **Workspace65.md** covers search, roles, personal dashboards, layout recall and guided help.
- **Comms65.md** explains station tests, audio buffering and processing, alternate gateways, and incident review. Test each gateway against the same live service. Recheck your destinations and rearm the microphone after reconnecting.
- **Studio65.md** covers drawing import, scenic assemblies, audience reactions, rendering and client presentations in the Windows app.
- **Broadcast65.md** covers NDI sources, graphics, shot rehearsal, stream budgets and the four output designs.
- **Planning65.md** explains the event builder, dependencies, production book, resource proposals and forecasts.

- **Reliability64.md** covers protected caller controls, revision tracking, conflict review, media pacing and distributed64.py for disposable multi-PC rehearsals.
- **Intercom64.md** explains role routing, private groups, director controls, pinned messages and handoff.
- **Hardware64.md** explains optional hardware connections. Rehearse with simulated devices before enabling output. ATEM uses a separate Node dependency. The Companion integration is a local developer module.
- **AV64.md** and **Company64.md** cover A/V engineering, tour logistics and verified production transfers between Windows installations.

Stop the service and back up the workspace, including any active journal. Extract the complete kit into a new directory. Use **serve** with the existing database and HTTPS settings. Avoid initializing a replacement database. Upgrade the gateway and both workers together when failover is configured. Update each desk and reload each phone page.

- **Readiness63.md** covers the planner web companion, workstation reports, scheduled tests, a second gateway and offline recovery. Use a separate route key when adding a second gateway. Update all gateways, the witness and both workers together.
- **Intercom63.md** covers listening recovery, adaptive audio, the crew matrix, program audio, IFB, tally and activity. A recovered connection leaves the microphone closed.
- **Caller63.md** covers command center, presenter tracking, media checks, room monitoring and conditional paths.
- **Spatial63.md** and **Workflow63.md** cover Windows design studies, room turns, standards, equipment and closeout.
- **Design62.md** covers shared design history, Show Lock, published media and drawing review. Media chunks, drawing revisions and notes increase database and backup sizes. Retain adequate disk space on every replica.
- **Intercom62.md** explains the new headset checks, control keys, presets, call lights and audio bridge.
- **Caller62.md** explains the presenter display, private messages, rehearsal timeline and isolated stress simulator. Run **python -B rehearse.py --gui** on a test computer with Tk installed. Keep the simulator away from an active show.
- **AV62.md** explains the optional monitoring adapter and its local prerequisites. Only use interfaces and switches provided by the network owner.
- **Purchasing62.md** describes the Financials workflow.

## Prepare a host

1. Extract **PlannerServer.zip** to a dedicated folder on a machine with Python 3.10 or later. No extra Python packages are needed. Run under a dedicated account. Restrict access to the service, database, backups and certificates.
2. In that folder run `python server.py init`. The initial key appears once and expires in 365 days. Store it privately. The default database is `PlannerServer/operations.sqlite3` under the current account's home folder. To choose another local disk path use the same `--db` option with every command. Do not place the working database on an SMB or cloud sync folder.
3. Start a private local trial with `python server.py serve`. Keep this process running. On this PC use `http://127.0.0.1:8791`. To stop the service press Ctrl+C.
4. In **Show Operations > Project & sync > Production server**, sign in with an administrator key. On the very first connection select the seed checkbox to copy the entire current Operations workspace if appropriate. Leaving it clear initializes an empty shared calendar. Later sign-ins never replace an existing server database. **Sign out** switches back to the local workspace.
5. For a second PC or phone, use a managed private network or VPN and a certificate trusted by all devices. Limit inbound connections to authorized devices. Use a dedicated service address. Do not expose this service to the public internet. Replace the example LAN address and filenames below with your host's actual interface, certificate chain and private key.

```text
python server.py serve --bind 192.168.10.5 --port 8791 --cert fullchain.pem --key private.pem
```

Use the full matching HTTPS name in Planner and on phones, for example `https://planner.example.invalid:8791`. Do not bypass certificate warnings. The address must have no path. Remote HTTP is refused. Testing from a phone means using the server name, since a phone's loopback address points to the phone itself.

## Upgrading an existing host

Back up the server first. Schedule a break in edits, save or export outstanding changes and close all desks. Stop the old process. Extract the complete 6.10.1 kit into a fresh folder, then run `serve` under the same account with the same database, certificate and bind options. Do not run `init` again. The first start adds synchronization, report and crew tables. Allow extra time for a large photo history. Verify the booking and keys before reopening access. Keep the original backup for rollback. Update each desk and refresh field pages.

## Accounts and roles

- **Administrator** can edit every Operations record including budgets, crew and pay. Administrators manage access and view recent activity.
- **Planner** can edit all Operations records and publish and review copies. Planners cannot grant or revoke keys.
- **Technician** sees only the field copy for one assigned booking and can submit tasks, notes, photos and line checks. **Warehouse** adds tagged gear and sealed case movements for that booking.
- **Client** sees only a specific proposal issued to that account. A single approval or change request is recorded for each published revision. The workflow tracks decisions. It does not collect digital signatures or process payments.

Create a distinct key for every user under **Create access key**. Select the booking before creating a field or client account. Record the key immediately and deliver it privately. Anyone with the key can use that role until it expires or is revoked. Avoid sharing keys, signing in on shared devices or entering a key in a URL. The service stores a digest of each random access key. Access is checked on every API request. Revocation stops future requests and cannot remove information already displayed or captured.

Use **Access & history** to revoke a lost key. Create a replacement before the current one expires. A trusted operator with direct database file access can run `python server.py recover-admin --name "Recovery"` to create another administrator key. Revoke lost or unneeded accounts after recovery. Protect the service account and its database accordingly.

## Work across desks

Select the same server from each desk. Writes use an atomic revision check. The desktop refreshes every two seconds while idle, merges independent edits and checks for newly competing stock requests before resubmitting a merged revision. If two operators changed the same data, export the working copy and reload before reapplying changes. A network interruption leaves unsaved edits in the open desk. Retry after reconnecting or export before closing. Shared data includes booking snapshots. Room projects, source media and mail credentials remain on the local PC. Save and refresh linked gear from the PC with the room.

Small edits travel as changes relative to a specific revision. The server checks the revision, validates the resulting full document and saves it atomically. A missed sequence or a large change triggers a full download. The server retains 64 revision identifiers with compact changes and the latest 12 full documents. A retry after a lost save receipt can recognize a change already applied. If your key expires during a save, use **Replace access key** to sign in to the same server with a new desk key and retry. Export your working copy if a conflict remains.

## Crew channels

1. Select the same booking on each connected desk. Publish its field guide so assigned technicians and warehouse staff can join from the portal on their phones. Use an individual account per device. Joining from a second device with the same key disconnects the first session on that booking. Clients cannot join.
2. Open **Crew channels > Join**. Each booking starts with Production, Audio, Lighting, Video, Stage and Warehouse. Administrators and planners can open **Manage** to add or remove channels, including the defaults. Use up to 32 channels per booking and a unique name of up to 40 characters. Removing a channel deletes its message history and clears it from explicit assignments. Adding the name back creates an empty channel.
3. Under **Assign crew**, choose the account. By default each eligible crew account has access to **All current and future channels**. Clear that option to select a specific set. Select **Save assignment**. Saving no channels removes voice and text access for that person on this booking. Assignments follow the account key across restarts. Review access when issuing replacement keys. Managers can edit assignments, including their own. Keep private material out of crew channels.
4. Choose **Join voice** on each device and use headsets. The **Listen** column controls the channels you hear. **Talk** controls where you send your microphone. Use **All** or **None** in either column, or choose individual rows. A director can monitor all departments, talk to just Audio and Stage, then use **Talk > All** to call the full assigned crew. A live mic follows changes to the Talk selection. Mute it before changing destinations if you want to review them first.
5. Choose **Enable mic** and grant permission. The desktop may ask separately for the selected Windows input. Choose **Open mic** for full-duplex conversation, or use **Hold to talk** for a momentary call. Everyone can talk and listen simultaneously. You hear a person once even if several channels overlap. Planner does not return your own mic. **Mute sound** only silences your headphones. **Mute mic** stops transmission. An open mic stays live when you collapse the crew panel. The collapsed control indicates a live mic and lets you mute it immediately.
6. Choose a conversation under **Text**. Switching text does not change voice routing. Planner stores the most recent 100 messages per booking and channel in SQLite. Server backups include these messages. Voice is relayed live without recording. **Leave voice** keeps text connected. **Leave** exits the booking intercom.
7. Losing an assignment stops access to that channel. New assignments never turn on a mic or automatically expand a live call. Deleting a booking removes its plan and messages. Withdrawing a field guide disconnects its field users. Reissuing it restores their assigned access. Revoked or expired keys lose access. If the network drops, text reconnects and the mic stays off. Check your destinations before rejoining voice. Keep phone pages awake and visible.

Use the same HTTPS endpoint and port for the API and WebSocket upgrade at `/channels`. Ensure any proxy supports WebSockets and keeps the connection open. **Opus if supported** targets 24 kb/s per microphone when all relevant peers can decode it. In group voice this requires all visible members to support Opus. Whisper mode checks the other participant. A browser without WebCodecs, an incompatible peer or **PCM only** uses uncompressed 16 kHz mono PCM at 256 kb/s. Allow for PCM when planning the network. For 15 live mics with everyone monitoring everyone else, budget about 3.84 Mb/s inbound and 54.1 Mb/s outbound on the host for audio alone. Allow additional capacity for protocol overhead, data, photos and Wi-Fi retransmissions. Each listener can receive 14 distinct streams. Subscribing to overlapping channels does not multiply a sender's audio. Late frames are discarded to avoid a growing backlog of stale cues.

### Beltpack, monitoring and priority talk

Before joining voice, open **Audio setup > Refresh devices**. Pick the microphone and headset or leave system defaults. Some browsers show device names only after granting permission. On Windows, entries marked **Windows** use the native input bridge. Use the system output selector if the browser limits output selection. Choose echo cancellation, noise suppression and automatic gain as needed. Browser support varies. The native bridge uses a local echo estimate, a noise gate and gain control. Start with a 40 ms playback buffer. A larger buffer tolerates more timing variation and adds delay. Leave voice before switching devices.

After **Join voice**, open **Channel mixer**. Adjust volume and stereo position for monitored channels. **Mute** silences that channel locally and **Solo** isolates one or more selected channels. These controls leave the Talk destinations unchanged. A speaker on overlapping channels is heard once through the loudest eligible strip. Equal levels use the first matching channel in the list.

Choose **Enable mic** in Crew channels before opening **Detach beltpack**. Allow a pop-up for the production host when using a browser. Use the separate window to set Listen and Talk, hold a talk key or open the mic. Closing or docking the beltpack mutes transmission. The main window owns the connection. Keep it open and visible.

Administrators and planners have **Hold priority**. To delegate it to a stage manager on a field key, use **Manage > Assign crew > Allow priority talk > Save assignment**. With your mic enabled and closed, select the required Talk destinations and hold the priority key. Other audible crew voices fade to 20% during your transmission and recover on release. Priority respects all channel permissions and local mute settings.

### Whisper mode and direct messages

Use one account key per person. Both people must have crew access to the same booking and share at least one assigned channel. Field staff need a published guide. Clients cannot participate. A shared key gives everyone using it access to the same conversations.

**Whisper on a live show**

1. Both people choose **Crew channels > Join > Join voice** and leave sound on. The sender selects **Enable mic**. Use headphones. Whisper keys appear for compatible voice stations that share a channel. Clear **Receive Whispers** to turn off Whisper at your station while keeping channel audio. Program sources and external bridges cannot use these keys.
2. Under **Whisper**, hold the person's name to speak. In **Direct**, you can also select the person and hold **Hold to Whisper**. Only that person hears your mic. There is no ring. Both people keep their channel selections and normal monitoring levels. The other person's mic stays under their control. To reply privately, they must use your Whisper key.
3. Release to mute, or double-click to latch and press once more to mute. Keyboard users can hold Space or press Enter to toggle. Check the live name on the banner. Whisper closes any open crew mic and never reopens it on release. Use the regular Talk controls to speak to crew again. Leaving voice, losing focus or losing the last shared channel stops your Whisper.

Planners and administrators can choose **Manage**, select an account, change **Allow starting Whispers and private calls** and save the assignment. Existing accounts retain permission by default. For a new phone key, tick **Allow this person to start Whispers** during pairing to grant it. Turning it off ends that person's outgoing Whisper or private call and prevents new ones, including group invitations. They can still receive, accept an invitation and send direct text. Changes take effect live per booking. Presets and shift handoffs leave this permission with the account.

**Direct text and ringing calls**

Open **Direct** and choose a person under **To**. Check their identity and select **Send**. Offline recipients see unread messages when they return. Text selection keeps your crew routing unchanged.

For an invited conversation, choose **Private call** (called **Whisper mode** on older clients). You leave crew audio immediately. The other person can **Accept** or **Decline**. Invitations expire after 30 seconds. Each person starts muted. Choose **Enable mic** on each device for two-way speech. Check **Listen to crew at 25%** to hear selected channels at a reduced level during the call. After **End**, choose **Crew > Join voice** to rejoin with your mic off.

Each pair has a separate thread per booking. Only its two participants can open it in the app while eligible. The server keeps the last 100 messages for the pair in SQLite and includes them in backups. Losing access hides the thread. Restoring access to the same accounts can make it available again. The host can read stored messages. Use HTTPS and protect the host and backups. This service has no end-to-end encryption. The server relays voice without recording it.

### Rehearse with 15 users

Use a test booking with individual accounts, the intended headsets and the venue network. Confirm a call to two departments, a return call while the director is speaking, an all-call and a listener excluded from a private discussion. Change an assignment while live and confirm the removed route stops immediately. Try a chat switch during speech, concurrent edits, conflicting edits and field submissions. Interrupt a device connection, check the mic stays off after reconnect and test revocation. Agree on backup communications for loss of power, coverage or the server.

Run `python -B -m unittest discover -s Build/ShowServer`, `node Build/ShowServer/test_sync.cjs` (jsdom), `node Build/ShowServer/test_load.cjs` (ws), `node Build/ShowServer/test_channel_audio.cjs`, `node Build/ShowServer/test_desktop_mic.cjs` and `node Build/ShowServer/test_channels_browser.cjs` (Playwright Chromium). Set PLANNER_ROUNDS to 120 for one minute. PLANNER_USERS supports 3, 6, 9, 12, 15, 25 or 50. Run `node Build/ShowServer/test_scale.cjs` for a complete 15, 25 and 50 user rehearsal. The two larger stages assign users to six separate departments with an all-call director. The default sends from every mic on three overlapping channels. Set PLANNER_MATRIX to split for a director calling all crews while the other users hear two channels and speak to one. Set PLANNER_MATRIX to whisper for seven two-person calls with direct texts and a fifteenth user monitoring all channels. To exercise TLS set PLANNER_TEST_CERT, PLANNER_TEST_KEY and NODE_EXTRA_CA_CERTS to the test certificate, key and trusted certificate paths. Use a disposable certificate valid for localhost and 127.0.0.1. Tests use synthetic data and exclude physical device latency.

## Field reports and client decisions

1. Choose the booking. Use **Publish field guide** to share a snapshot of tasks, calls, manifests, cables and eligible gear with assigned field staff. Check that names, movement details and notes are appropriate to share. Use **Update field guide** after a change.
2. Field staff open the server address in a browser, sign in with their key, and use **Scan QR** to take a photo of a cable or equipment tag. Search is also available. Record the result or submit a task, note or photo. Keep the page open when offline. Unsent reports are kept locally in this browser until accepted or discarded. To resume after closing, reconnect online using the same key in the same browser. A stale report needs review against an updated copy. Keep the exported offline field guide for disconnected starts.
3. On the desk choose **Refresh inbox**. Inspect any attachments. Choose **Review** and apply each valid record once or mark it reviewed without applying. Leave conflicts pending with **Cancel**. Recorded asset movements and task dependencies are checked again before applying. Publish the new field copy before the next scan cycle. Phones use **Refresh** for updated copies and recent report status.
4. For clients, select one recipient and proposal tier, add a design description and optional rendering, and choose **Issue to this client**. Only the selected tier, its package details, terms, public description and image go to that recipient. Review this information before sending. A newer issue supersedes an earlier one. The client signs in through the same browser address and approves or requests changes online. Price, booking and linked design changes can require reissue. Check the company, estimate and approval before invoicing.
5. **Withdraw all published copies** stops further access to current field and client copies for this booking. **Revoke** removes one account. Old offline reports may need manual reconciliation. Photos and reports remain in the database for the operator to review.

## Backups and recovery

Run `python server.py backup --out practice-backup.sqlite3` with a fresh destination filename. SQLite creates a consistent copy, including account data and reports. Protect it and keep an independent backup away from the host. Files & exports in Planner backs up Operations only. The server retains the most recent 12 internal document versions and keeps report attachments and published copies, so monitor disk space.

To rehearse recovery, copy a known backup to a separate location and run `python server.py serve --db practice-backup.sqlite3 --port 8792` against that copy. Test locally with a separate desk. Verify the expected shows, account status, inbox, approvals and stock. Keep the latest database intact and reconcile newer changes. A restored account list may include previously revoked keys. Review or revoke them before reconnecting remote devices. Stop all writers before switching the host to the verified database and restart with the selected database path, regular port and trusted certificate.

## Scope

The default service uses one host for a trusted production team. For automatic worker failover, deploy the optional three-host configuration in Resilience.md. It does not install Python, register a Windows service, open firewall ports, configure identity providers or provision TLS certificates. The standalone host, or the witness and at least one worker, must remain online. Each Operations document is limited to approximately 96 MB and image attachments are compressed before upload. Use separate test credentials and synthetic bookings for rehearsals. In a source checkout, run `python -B Build/ShowServer/test_server.py` for local API tests and `node Build/ShowServer/test_desk.cjs` with jsdom installed for the desktop and browser integration checks.
