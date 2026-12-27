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

## Accounts and roles

- **Administrator** can edit every Operations record including budgets, crew and pay. Administrators manage access and view recent activity.
- **Planner** can edit all Operations records and publish and review copies. Planners cannot grant or revoke keys.
- **Technician** sees only the field copy for one assigned booking and can submit tasks, notes, photos and line checks. **Warehouse** adds tagged gear and sealed case movements for that booking.
- **Client** sees only a specific proposal issued to that account. A single approval or change request is recorded for each published revision. The workflow tracks decisions. It does not collect digital signatures or process payments.

Create a distinct key for every user under **Create access key**. Select the booking before creating a field or client account. Record the key immediately and deliver it privately. Anyone with the key can use that role until it expires or is revoked. Avoid sharing keys, signing in on shared devices or entering a key in a URL. The service stores a digest of each random access key. Access is checked on every API request. Revocation stops future requests and cannot remove information already displayed or captured.

Use **Access & history** to revoke a lost key. Create a replacement before the current one expires. A trusted operator with direct database file access can run `python server.py recover-admin --name "Recovery"` to create another administrator key. Revoke lost or unneeded accounts after recovery. Protect the service account and its database accordingly.

## Work across desks

Select the same server from each desk. Writes use an atomic revision check. The desktop refreshes every two seconds while idle, merges independent edits and checks for newly competing stock requests before resubmitting a merged revision. If two operators changed the same data, export the working copy and reload before reapplying changes. A network interruption leaves unsaved edits in the open desk. Retry after reconnecting or export before closing. Shared data includes booking snapshots. Room projects, source media and mail credentials remain on the local PC. Save and refresh linked gear from the PC with the room.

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
