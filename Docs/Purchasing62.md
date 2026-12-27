# Equipment purchasing in 6.2.0

Open **Show Operations > Financials > Purchasing**. Start with the warehouse's owned counts, dated bookings, committed rental quotes and repair history. Use **Inventory** to correct the source records. The comparison uses warehouse dates and looks back and ahead 365 days.

## Evaluate a purchase

1. Choose **Review** on a product. Compare use, rental spend, repair parts and next peak. Use is reserved owned unit-days divided by today's capacity over the past year. Next peak reflects overlapping demand including external hires. Tentative lines are excluded from that peak.
2. Choose **Model inputs**. Enter additional units, price per unit, per-show operating cost, annual overhead, repeat share of past savings and target payback in months. The price and per-show cost update the product's cost inputs. Leave the external rate blank to use quote history or enter a comparison rate.
3. Choose **Add opportunity** for work outside the booked demand. Enter a reference, the missed or expected job date, missing units, additional net margin per unit, and probability. Use **Lost** for past work that could repeat and **Pipeline** for future possibilities. Change to **Closed** when booked, declined or obsolete. Avoid counting a job twice.
4. Review the reason for the recommendation. Export **Decisions CSV** for purchasing review. No action on this screen creates a purchase order, reserves equipment, retires a unit or adds stock.

## Read the calculation

The model compares the proposed added capacity against overlapping work. Quoted spend includes fees. Avoided rentals use unit cost less per-show operating expense and exclude fees. The larger of repeat-adjusted historical savings and upcoming savings contributes to the annual estimate so that a repeating show need not count twice.

Weighted leads use the smaller of missing units and modeled units, multiplied by net margin and probability. The model adds eligible lost and pipeline contributions, then subtracts annual overhead and estimated parts cost for the added units. Payback in months equals 12 times the proposed capital cost divided by a positive annual benefit.

For example, 12 extra cabinets at $435 require $5,220. If the estimated annual benefit after upkeep is $4,264.80, simple payback is about 14.7 months. Change the quantity and repeat share to compare a conservative case before deciding.

Resolve **Review** rows with incomplete inputs. Verify actual spare requirements for **Retire review** and reconcile outstanding work for **Service review**. Check transport, financing, storage and labor assumptions separately.
