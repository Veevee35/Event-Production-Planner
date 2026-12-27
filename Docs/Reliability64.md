# Run a connected rehearsal in 6.4.0

Start on a practice booking. Match all desk and host builds, refresh phone clients and give each operator their own account. Back up the real workspace separately. Keep a second way to communicate while checking the crew network.

## Hand the caller desk to a backup

![Caller controls](Guide/Standby64.png)

1. Have two planners or administrators open **Show Operations > Show & crew > Show caller** for the same booking. Join as Director and agree who is calling. Two windows with the same key cannot serve as separate callers.
2. On the primary desk choose the backup by name and key identifier. Choose **Protect controls**. Check both displays before continuing. The active caller can use **Change backup**.
3. Hold the rehearsal, agree on the cue number and stop outgoing manual camera tally. On the designated backup choose **Take control** and confirm. Caller roles swap. The rundown stays in place. A takeover does not send GO. Pending hardware commands are discarded.
4. Confirm the current cue, presenter, program, preview, tally and intercom. Re-arm any intended hardware actions deliberately. Resume with the new caller. The active caller or an administrator can **End protection** to return to shared control.

This is a manual transfer between people on a working server. For worker, witness and gateway recovery see [Readiness63.md](Readiness63.md). Intercom, independent tally controls and physical devices need their own checks.

## Find a desk that is falling behind

![Revision comparison](Guide/Inspector64.png)

Open **Show Operations > Project & sync > Production server > Live server dashboard** as an administrator. The phone companion also provides **Workstations**.

- Find the view by operator and build. A single workstation can have multiple views. Check heartbeat age before relying on a reading.
- Compare an Operations revision with the shared workspace. Design views compare against recent observations of the same design scope. A lone Design view cannot confirm that all peers received a change.
- Look for pending edits, upload, download or verification progress. Let transfers finish and close forms when ready. If the gap persists, check the connection, export unsaved work and verify the other desk can see a harmless test edit. A matching number alone cannot verify the contents of every local file.

## Choose between competing changes

![Review competing edits](Guide/Resolve64.png)

1. Use separate keys and change the same field on two desks. Save one edit, then attempt the other. Keep a working export before discarding anything.
2. When a save reports a conflict, choose **Resolve fields**. Compare both values against the original. Review a whole record when one side added or removed it. Choose a source for every difference.
3. Use **Save reviewed changes**. The desk validates the result. If a newer revision arrives or the working copy changes, review again. A stock shortage still requires changes in Warehouse or the booking.
4. In **Show Planner > Share layout > Design revisions**, use **Compare properties** on a compatible revision. Review matching objects and available settings. Choose **Apply reviewed properties to room**, inspect the room, then publish with a reason when ready. Applying the preview does not publish the room.

## Keep transfers out of the way of voice and calls

The host spaces media chunk requests and increases spacing during voice activity and recent cue traffic. Operators do not need to turn it on. Watch **Media chunks paced** in the dashboard while transferring a large rehearsal file. Check the receiving desk reaches verification and compare cue response and voice with and without the transfer. The counter records delayed requests. It does not guarantee bandwidth or sound quality. Stage essential media before doors.

## Run a rehearsal from separate PCs

![Rehearsal results](Guide/Distributed64.png)

Use the same extracted PlannerServer.zip on every PC. This test creates a temporary schedule and synthetic users. Never give it your live server credentials. Use an unused port and a new output directory. Replace the example address and DNS name with the test host and a name covered by the certificate. From the kit directory on that host run

```powershell
python distributed64.py host --bind 10.15.0.20 --name test.example.invalid --port 8896 --cert test.pem --key test-key.pem --users 15 --runners 3 --seconds 600 --out Trial01
```

Give each runner a different private ticket from Trial01. Keep the server key on the host. On each participating computer use its own ticket number. If the issuer is already trusted, omit the CA argument.

```powershell
python distributed64.py join runner-1.json --ca root.pem
```

Three runners share 15 stations, five apiece. They wait for one another, run concurrent edits, texts and all-call audio, drain traffic, reconnect one station each and repeat. For a single-PC check omit the bind, name, cert and key flags and start separate join processes on that PC. Choose 2–30 stations, at least two runners up to the station count, and 6–86,400 seconds.

Open **results.html** alongside **results.json**. Check delivery, saves, retried conflicts, API p95, reconnect time and late cycles for every runner. Investigate a failed or incomplete run and repeat any run flagged for pacing. A missing final report is inconclusive. Delete copied tickets. Allow time for a separate headset and physical network test at the venue.
