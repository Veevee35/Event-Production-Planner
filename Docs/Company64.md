# Advance and transfer a production

Save each room and create a separate booking for each city in Show Operations. Use one common time basis across stops. Record any local offset in notes. The travel calculation uses the entered wall times without converting time zones.

## Link tour stops

![Multi-city tour](Guide/Tour64.png)

1. Select the booking with the baseline equipment. In **Show & crew > Tours**, choose **New tour**. That booking becomes the master. A booking belongs to one tour at a time.
2. Use **Add stop** for another calendar booking. Enter the incoming route, travel minutes and local changes. Review the order by checkout time. Negative free minutes mean travel uses more time than is available between the previous return and the next checkout. Allow separately for loading and rest.
3. Choose **Review gear** on a stop below the master quantities. Inspect and apply the increases. Larger counts and local additions stay in place. Recheck inventory, availability and rental orders after each change.
4. Use **Set master** to change future comparisons, **Detach** to release a non-master booking, or **Dissolve** to remove the grouping. The calendar bookings remain. **Export CSV** shares the current stop list.

## Reuse venue details

![Venue history](Guide/Venues64.png)

Under **Show & crew > Venues**, choose **Register venue**. Record the room and dimensions, dock access, power locations, rigging document references, contacts and dated production notes. Choose **Link booking** with the intended booking selected. The history lists dates, layout filenames and notes. **Select** opens a linked booking. These references do not copy the room or its documents. Reconfirm them with the venue before the next visit.

## Review a technical rider

![Rider decisions](Guide/Rider64.png)

Open **Show & crew > Technical rider** on the intended booking. Choose **Paste rider** or **Open text file** for plain text. Use a section heading for free text and pipes or tabs for quantities. For example

```text
[Stage]
Clear the center line for the entrance
Audio | Hosts | 3 | Wireless mic
Video | Confidence screens | 2 | MON-32
```

Choose **Import requirements**. Each import appends rows. The fourth column can match a unique product name or key. Use **Review** to link ambiguous entries, confirm the planned quantity and document a decision. Verify availability separately. **Accepted** requires any known shortage to be resolved. **Exception** requires an agreed alternative or note. Use **Assign task** for follow-up in Readiness. Removing a rider row leaves that task in place. Export decisions as CSV.

## Compare profit scenarios

![Comparing options](Guide/Margin64.png)

Open **Financials > Profit scenarios**. Save the baseline budget, then choose **New scenario**. Give the option a name and enter total proposed revenue. Enter increases or savings for equipment and transport as signed amounts. Add subcontractor hours and rate, headcount, regular and overtime hours per person, overtime multiplier and any additional days and daily cost.

Compare costs, profit, change and margin. Two people at $50 per hour for three regular hours and two hours at 1.5 times their rate add $600. Options recalculate when the budget changes. Export a CSV to preserve a point-in-time comparison. Accepted changes still need to be entered in the actual budget and quote.

## Transfer one production to another Windows desk

![Portable production](Guide/Package64.png)

1. Save the room and booking, pause edits and verify the selected show. Assemble a dedicated folder with approved models, textures, media, drawings and paperwork, including external dependencies. Review it recursively. This export can include internal costs, contact details and private materials.
2. Under **Project & sync > Portable production**, choose **Create package**. The desk writes Production-transfer.json in Exports. Choose the matching .tsav room, the optional asset folder and a new ZIP location. The transfer contains the selected booking, related product definitions and, when available, the current and upcoming cues. It is not a backup of the whole server.
3. Transfer privately. On the destination desk choose **Restore package**. Select a trusted ZIP and a new destination. The helper verifies each manifest entry and SHA-256 digest and refuses to overwrite files. Recopy a damaged package from the source.
4. Copy the room into your project folder, open it and relink external assets. Choose **Import booking** and select Booking.json. Confirm the new undated booking. Owned counts in the destination stay intact. Review new products, dates, event times, travel, budget, contacts and order quantities before reserving inventory. Reconfirm rentals. Original order quantities are cleared.
5. On a connected desk use **Restore cues** only with an empty rundown. Cues are queued without sending GO or restoring protected starts. If the archive holds a current cue plus 300 upcoming cues, the former current cue stays in the archive and the 300 upcoming cues are queued. Check schedule, media, roles and fixed start times before rehearsing.

Retain the source show until the receiving team has opened the room and verified the booking, equipment and cues.
