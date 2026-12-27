# Production planning in 6.5.0

These five tools use your current **Show Operations** booking and warehouse. Work on a practice booking first. Enter show times using the warehouse clock. Confirm the time zone, especially when advancing a tour.

## Generate a show from a brief

1. Open **Show & crew > Show builder > Edit brief**. Name the production and enter the venue, expected attendance, room width and depth in feet, client budget, hourly labor cost, venue access and running time. Select Conference, Concert, Worship or Banquet. Choose audio, video, lighting, camera count and optional stream recording. Enter any additional requirements for the crew.
2. Choose **Generate plan**. Review the stage allowance, audience area, staffing, equipment, estimated cost, rehearsal and doors. A warning flags a tight seating plan or an estimate above the client budget.
3. Choose **Preview native layout** to check the dimensions in the 3D builder. A successful check updates the stage allowance and dependent estimates. If the layout fails, review the native message and adjust the brief before building.
4. Choose **Edit line** against a requirement. Map it to a product in the same category and enter a quantity and internal unit cost. Use zero to omit a line. Use only one line per mapped product. Regenerating the brief resets these draft adjustments.
5. Choose **Create booking** and review the reservation window before confirming. This always creates a new booking. An existing booking remains unchanged. Review unknown stock counts under **Warehouse > Inventory**, replace open roles under **Show & crew > Crew > Edit & assign**, and check activity times in **Calendar**. Verify the estimate in **Financials > Budget**.
6. With a new empty 3D project active, choose **Build 3D room** and confirm. Inspect the result in the main application. The native room uses the brief. Booking-level substitutions and free-text notes do not configure physical equipment or custom 3D models.
7. Edit the room and save it. Select **Link saved show**, choose the matching booking in the destination list and review the equipment changes before saving. This replaces generated quantities with the saved room pull except for manual overrides. Check remaining stock requirements, run **Change impact**, then sync the relevant costs in Budget.

Planning assumptions apply to one performance. The example template allows 45 minutes of rehearsal, 15 minutes before and after rehearsal, 30 minutes between doors and the performance, and roughly half the setup time for strike. It estimates overtime after eight hours at 1.5 times the entered rate. These are editable allowances. Verify actual labor terms, room capacity, availability, travel, power, cables, warehouse preparation and vendor costs separately. New generic products have unknown owned quantities. No invitations go out automatically.

## Optimize an equipment combination

1. Select a booking with checkout and return dates. Open **Warehouse > Equipment optimizer**.
2. Choose a product in **Product profiles** and select **Edit profile**. Record the family, interface, show cost, setup minutes per unit, peak watts, weight, dimensions and output. Use a common rating such as lumens across the family. Repeat for the requested equipment and each possible substitute.
3. Select **Balanced**, **Cost**, **Truck space**, **Power** or **Setup time**. The tool considers dated stock, competing requests and committed inventory. It checks category, family, interface, minimum output, physical dimensions, weight and draw. The combination allocates each spare unit only once. An alternative can cover part of a shortage.
4. Read the warnings and inspect the proposed substitutions. The calculation covers as much of the profiled demand as possible before minimizing the selected measure. Balanced normalizes the four measures within each family and gives them equal weight. Volume uses the product dimensions. Use actual cases in the truck packer to confirm transport space.
5. Choose **Export CSV** to review with the department lead. **Review combination > Apply combination** rechecks the availability and writes reservation overrides to the selected booking. Look in **Substitutions** for the history. Check the rider, 3D design, loads, patch, packing, paperwork and budget after each change.

Incomplete profiles and unknown counts require attention. The tool preserves checked-out quantities and skips tentative lines and quantities covered by orders. Review sealed cases or existing picks before applying substitutions. Split very large families if the tool flags the analysis limit of 60 requested products or 120 alternatives per family.

## Issue a production book

1. Select the correct booking. Save and refresh the latest linked design. Check the crew roster, schedule, readiness, cable traces and equipment list.
2. Choose **Show & crew > Production book > Edit issue details**. Provide an issue name, venue address, approved emergency and duty contacts, medical point, meeting location and distribution notes. Confirm these with venue staff before issue. Only opt in to crew contact details for authorized recipients.
3. Inspect the open checks. A linked room provides a plan and elevation of equipment centers with a numbered register in meters. Nearby markers may share label space. Without positions the tool shows a concept from the brief, if available. A concept is unsuitable for field dimensions.
4. Choose **Export book > Export HTML**. Open Production-book.html from Exports. The linked contents lead to venue instructions, schedule, crew, assignments, drawings, signal diagrams, patch lines, equipment, cases and rider decisions. Absent records remain visibly incomplete.
5. Print from the browser or select a PDF printer. The HTML is self-contained. It includes internal information such as crew names and emergency contacts. Review the file before distribution. Update the issue and export again after approved changes.

## Find the critical path

Use **Trucks & field > Load-in** to record venue access, available crew, durations, prerequisites and any required truck cases. Assign shared leads or exclusive work areas to tasks that cannot run together. Resolve missing truck arrivals or circular dependencies there first.

Open **Show & crew > Critical path**. The chart calculates how long a task can move without pushing the modeled finish later, keeping the resource order fixed. Orange tasks have zero float. Blue tasks show their float in minutes. The constraints table lists task and resource dependencies. This analysis supports up to 300 installation tasks per schedule.

1. Check the rehearsal and doors targets. The tool uses the first rehearsal and the first Doors entry when present. Otherwise it suggests times based on the installation finish.
2. Choose **Simulate delay**. Confirm rehearsal duration, both milestone times, one affected task and extra minutes. Choose **Recalculate**. The tool extends that task, recomputes resource use and estimates the earliest feasible rehearsal and doors.
3. Compare the target, baseline and delayed rows. For example, a 45-minute critical delay can consume 15 minutes of margin on either side of rehearsal and leave doors 15 minutes late.
4. Export CSV for review. Only **Review calendar update > Update calendar** writes installation calls. It preserves fixed calls, rehearsal and doors. Resolve conflicts manually and communicate revised call times. For an agreed permanent change, update the duration in Load-in. Use **Reset to calendar** to clear the scenario and read the current milestones again.

## Estimate from historical outcomes

Select a future booking and open **Financials > Show predictions**. Up to twelve earlier productions with scorecards or actuals are considered. Relevance depends on inventory overlap, scale, venue and event type. Matching relies on stored information in this workspace.

- **Labor** uses completed shifts. Where both shows have planned hours, the estimate scales the upcoming labor plan by historical actual-to-plan ratios. Otherwise it uses observed hours.
- **Setup** uses recorded setup minutes from Scorecards. **Overtime** uses completed timecard hours above each shift threshold. **Crew** rounds the weighted number of people with timecards upward.
- **Profit** applies the weighted margin from reconciled costs and actual revenue to this booking’s planned revenue. Check unresolved variances in Post-show if no margin appears.
- **Equipment risk** compares current dated demand and stock, alongside earlier orders for the same product. A past rental may have been intentional. Check tentative holds and products with unknown counts separately.

Read the sample count and range for each measure. Open shifts and missing observations do not count as zero. Estimates with fewer than three comparable results are preliminary. **Export CSV** includes the supporting examples. The tool leaves prices, staffing and reservations unchanged.
