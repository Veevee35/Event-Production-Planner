// Website-only checks. The first lesson supplies the illustration. Every linked
// lesson points back to the same check without changing its ID or chapter number.
export const checks = [
  {
    id:"recovery", title:"Recover a room without losing the original",
    links:[["history","Compare saves"],["serverbackup","Server backups"],["package64","Transfer a production"]],
    caption:"Compare the two room revisions before restoring an earlier save as a copy.",
    steps:[
      "Back up the **.tsav** room, Revisions folder, models and media. In Operations, use **Files & exports > Export backup**. A shared server needs its own database backup.",
      "If Planner rejects a damaged show, keep the room that is still open. Note the section named in the error. In **Project & sync > Revisions**, choose **Compare saves**, then **Restore earlier as a copy**.",
      "Check the copy’s objects, lighting patch and timeline before linking it to a booking. If a plan import fails a department check, return to a known good export."
    ],
    done:"I verified the recovered copy and kept my original files."
  },
  {
    id:"stock", title:"Reconcile the pull and the truck",
    links:[["stock","Check inventory"],["calendar","Compare bookings"],["inventory","Refresh the room"],["truck","Pack the truck"]],
    caption:"Compare the required quantity with Free for show over the entire reservation window.",
    steps:[
      "Set dates from prep through return. In **Warehouse > Inventory**, use **All conflicts**. Two overlapping bookings with the same name still compete for the same stock.",
      "Refresh the linked room after removing or adding a kit. A released pull that disappeared no longer hides new demand. Review any manual quantities, including zeroes and spares.",
      "If a stock CSV fails, check the combined counts. Four owned units cannot cover three reserved plus two in repair. Correct the row before merging.",
      "In **Truck pack**, check the estimate flags. Record **Weighed full case** before relying on a case weight for automatic stacking."
    ],
    done:"I reviewed shortages, manual quantities and estimated case weights."
  },
  {
    id:"pricing", title:"Recheck the quote after a date change",
    links:[["rates","Set day percentages"],["proposals","Prepare a proposal"]],
    caption:"Use the day calendar to check which rate factor applies to each date.",
    steps:[
      "Open **Financials > Day rates**. Find the affected dates and check **Day percentages** against prep, travel and show days. Changing a factor reopens cost review.",
      "Compare **Pricing CSV** with the budget. A $1,000 day billed at 33.33% should extend to **$333.30**. A 1.5-hour line at $99.99 per hour should show **$149.99** on the desk and server.",
      "Review the revised total before issuing a replacement proposal."
    ],
    done:"I checked the date factors and reviewed the revised total."
  },
  {
    id:"patch", title:"Check the actual patch and LED positions",
    links:[["fixtures","Patch the lights"],["programming","Check Art-Net"],["tiles","Assign LED cabinets"],["patterns66","Trace LED ports"]],
    caption:"Use the console’s Patch view to compare the selected fixture mode with its channel range.",
    steps:[
      "Stop Art-Net output before editing. Open **Quick tools > Light console > Patch**. Compare the active mode’s channel count with the allocated range. For example, addresses 101 through 116 span 16 channels.",
      "If a profile says **Preview only**, read the reason in the fixture review. Compare the physical mode and address with the patch. Resolve any conflict or choose a supported profile before an output test.",
      "Refresh gear after changing an LED wall. In **Warehouse > LED cabinets**, view the wall from the front. Scan only occupied positions. An opening in a 2 × 2 wall with three panels must stay empty."
    ],
    done:"I reviewed every output warning and matched cabinet IDs to occupied positions."
  },
  {
    id:"crew", title:"Reset the desk before a rehearsal",
    links:[["monitor69","Check the phone monitor"],["atem64","Rehearse a transition"],["caller","Call the show"],["presenters63","Return a microphone"]],
    caption:"Check that the phone follows the selected booking’s Program and Preview sources.",
    steps:[
      "After a booking is replaced or restored, old queued cuts and rehearsal frames expire. Keep control outputs disarmed. In **Crew**, confirm the booking, choose **Refresh**, select the camera switcher and start **Rehearsal mode** again.",
      "Put a wide shot on Program and a podium shot on Preview. Confirm both on the phone before a practice cut. Check the device and destination before arming any external control.",
      "In a practice rundown, call **GO**, **Hold**, then **Cancel**. Check that the cancelled speaker clears, even on an untimed cue.",
      "At presenter check-in, leave the mic field blank at **On stage** to retain the fitted pack. Confirm its physical return before recording **Mic returned**."
    ],
    done:"I verified the selected feeds, cancelled cue and microphone assignment."
  },
  {
    id:"field", title:"Test the field guide before dispatch",
    links:[["mobile","Import offline results"],["fieldreports","Review phone reports"],["assets","Check out gear"]],
    caption:"Review a returned field file in the matching booking before applying selected changes.",
    steps:[
      "After entering the schedule, open **Trucks & field > Field guide** and choose **Export phone guide**. Check the show, calls, truck trips, cable IDs, tasks and equipment on a phone in airplane mode.",
      "Use a practice label. Record a movement, select **Save results**, then use **Import field results** on the matching booking. Review each row before **Apply selected**.",
      "For connected reports, retry the original submission unchanged. If a different note conflicts with an existing receipt, compare it in the inbox and submit the new information separately. Reissue the guide after changes."
    ],
    done:"I verified a field result on the desk and resolved any conflicting reports."
  }
];
