# Planner production server

Run this optional service on one trusted host. It stores operations, users, published field packets, client estimates, reports and review history in SQLite. Local Operations and Windows file shares continue to work independently. Use the same Planner release on each desk.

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

Back up the server first. Schedule a break in edits, save or export outstanding changes and close all desks. Stop the old process. Extract the complete 6.0.2 kit into a fresh folder, then run `serve` under the same account with the same database, certificate and bind options. Do not run `init` again. The first start adds synchronization, report and crew tables. Allow extra time for a large photo history. Verify the booking and keys before reopening access. Keep the original backup for rollback. Update each desk and refresh field pages.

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

1. Select a booking on the connected desk. For technicians and warehouse staff, publish its field guide and have each person sign into the browser portal with an individual key. Clients have no access. Each booking has Production, Audio, Lighting, Video, Stage and Warehouse. These are conversation groups open to the whole assigned crew. Keep financial and other restricted information out of chat.
2. Open **Crew channels**, select the channel and choose **Join**. Send a test message. Minimize the panel to work elsewhere on the same show. An unread count appears for the joined channel. Reusing the same account on a second device in that channel disconnects the first.
3. **Join voice** starts in listen-only mode. Use a headset. Choose **Enable mic** and grant microphone permission. On Windows the app can prompt separately for the default Windows input if its browser cannot open it. Hold **Hold to talk** or focus that button and hold Space. Wait for the on-air indicator before speaking. Release for the next caller. **Mute sound** silences incoming audio. **Leave voice** keeps text open. **Leave** exits the channel.
4. The server relays one speaker at a time per channel. Switching channels or bookings stops voice. Text reconnects after a brief interruption. Check the message history before sending a pending draft again and rejoin voice explicitly. Keep the phone page open and awake. Browser background restrictions and screen locks can interrupt audio.
5. The newest 100 messages per booking and channel are stored in SQLite and included in server backups. Deleting a booking clears its live channel history. Withdrawing a guide disconnects field accounts. Reissuing it restores access to that booking's recent messages. Revoked or expired keys lose access. Voice is relayed live without writing audio to disk. The host can see the traffic it relays.

Use the same HTTPS endpoint and port for the API and WebSocket upgrade at `/channels`. Ensure any proxy supports WebSockets and keeps the connection open. A speaker sends 16 kHz mono PCM at 256 kb/s. With 14 listeners, allow at least 3.6 Mb/s of server outbound audio plus protocol overhead and bandwidth for Operations and reports. A slow listener can lose late audio instead of playing a backlog of old cues.

### Rehearse with 15 users

Start with separate accounts on a test booking and the intended devices, network and headsets. Verify chat, speaker handoff, readbacks, simultaneous independent edits, a conflicting edit and field submissions. Interrupt a device connection, verify chat reconnects and deliberately rejoin voice. Test an account revocation. Agree on backup communications for loss of power, coverage or the server.

For repeatable loopback checks in a source checkout, use `python -B -m unittest discover -s Build/ShowServer`, `node Build/ShowServer/test_sync.cjs` (jsdom), `node Build/ShowServer/test_load.cjs` (ws), `node Build/ShowServer/test_desktop_mic.cjs` and `node Build/ShowServer/test_channels_browser.cjs` (Playwright Chromium). Set PLANNER_ROUNDS to 120 for a one-minute mixed rehearsal. To exercise TLS set PLANNER_TEST_CERT, PLANNER_TEST_KEY and NODE_EXTRA_CA_CERTS to the test certificate, key and trusted certificate paths. Use a disposable certificate valid for localhost and 127.0.0.1. The tests create synthetic data and measure server delivery, excluding real microphone and device playback delay.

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

The service is a single-host option for a trusted production team. It does not install Python, register a Windows service, open firewall ports, configure identity providers or provision TLS certificates. The host must remain online. Each Operations document is limited to approximately 96 MB and image attachments are compressed before upload. Use separate test credentials and synthetic bookings for rehearsals. In a source checkout, run `python -B Build/ShowServer/test_server.py` for local API tests and `node Build/ShowServer/test_desk.cjs` with jsdom installed for the desktop and browser integration checks.
