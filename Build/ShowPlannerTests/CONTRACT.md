# Show planner integration and tests

The planner is a resizable Unreal window. The 3D room, **Inspector & tools** and **Show planner** share one event. For the operator workflow see [the standalone guide](../../Docs/Standalone.md).

## Module boundary

Use classic JavaScript in an isolated function. The host in `Build/ShowPlanner/app.js` owns navigation, persistence, file transfer and the loopback connection. Keep production files in `Build/ShowPlanner` and test pages and scripts in `Build/ShowPlannerTests`. Modules should work with local resources.

- Expose a `window.TSAV…` object with `render(root,ctx)`. The root is mounted and exclusive to the current department. Return a cleanup function for document or window listeners. Other methods must work before the first render and on old events with missing module state.
- Store serializable edits in the department's own area of `ctx.state`. Call `ctx.save()` after changes. It schedules synchronization. It does not rebuild controls or write the final `.tsav` file. The operator saves the event from the 3D window after sync.
- Use `ctx.uid()` for IDs, `ctx.esc(value)` for HTML and `ctx.toast(message)` for feedback. `ctx.csv(filename,rows)` takes arrays of cells with headers in the first row. Treat names, labels and notes as untrusted input. Escape markup and guard spreadsheet formula prefixes.
- Navigate with `ctx.go(key)`. Valid keys are `overview`, `inventory`, `cable`, `coverage`, `pa`, `rigging`, `power` and `truck`. A link to a department in a different window focuses its owner.
- Prefix module styles and reuse the controls, fields, cards, status colors, scroll containers and layout utilities in `app.css`. Verify both a wide monitor and a narrow window.

## Department windows

Drag a tab away from the Show planner bar and release it to move it into its own resizable window. Press Escape during the drag to cancel. Keep one department in the main planner. To bring a department back, click **Return to planner** or close its window. Finish any open form first. The window layout lasts for the current application session.

The loopback `POST /api/window` endpoint accepts `session`, `action` (`detach`, `focus` or `dock`) and a valid department key in `tab`. Each window reads the same versioned plan. Changes in different departments can merge on a revision conflict. Competing edits to one department stop synchronization and keep the unsent edits available for backup. Use **Export plan** before reloading in that case. A session change always prohibits merging.

`planner-tabs.test.js` exercises gestures, focus, save on return and concurrent edits. The packaged `-TSAVPlannerQA -TSAVPlannerWindowQA` check without `-TSAVWireMapQA` opens a second native browser, saves from it and checks the state after docking. Look for `TSAV_DEPARTMENT_WINDOW_PASS` and `TSAV_PLANNER_WINDOW_PASS`.

## Shared display units

Unreal saves the operator preference under `TenthSon.Previs.Display` in the local game user settings. The event wizard and the room toolbar change this same value. The initial load and scene refresh supply `ctx.scene.imperial`. Use `TSAVUnits.forScene(ctx)` from `units.js` for input, output, drawings and CSV headings. True selects ft, in, lb and lb/ft. False selects m, cm or mm, kg and kg/m. Ignore legacy cable and truck unit preferences.

The native `tsavunits` event tells the host to fetch the current scene. Finish an open dialog in the units shown when it opened before repainting. A unit change alone must preserve the plan and stay out of its edit history. Keep technical identifiers, product names, user text, source-file units and serialized quantities intact. Stock CSV imports read either `massKg` or `massLb` from the header, regardless of the active display.

## Scene and equipment

`ctx.scene` contains `name`, `imperial`, `room` and `devices`. The room has `width`, `depth`, `cx` and `cy`. Scene coordinates and dimensions are in meters, mass in kilograms and yaw in degrees. Positive X points toward the stage and appears at the top of the plan. Positive Y points to audience right. Native world transforms use centimeters internally.

| Record | Meaning |
| --- | --- |
| Device | `id` is the stable placed-object ID. `key` is the shared product key. `name`, `category`, `brand`, `model` and `source` describe the product. Use `x`, `y`, `z`, `yaw`, `width`, `depth` and `height` for placement. |
| Quantity and ratings | `qty` is required units. `massKg`, `watts` and `va` are per unit. Zero or missing ratings indicate missing data. Keep inactive products available for stock editing. |
| Components | `part` and `parentId` link inventory components to their assembly. `carried` distinguishes suspended hardware from bases and other ground equipment. Avoid counting an assembly and its parts twice. |
| PA | `tilt` is the top cabinet angle in degrees. `jointAnglesDeg` lists one relative splay per adjacent pair from top to bottom for flown and ground configurations. If absent, repeat `splay` for each pair. |
| FOH and drape | Raised FOH adds deck components to inventory. Ground and flown drape have different hardware. Flown drape enters the truss load review. |
| LED wall | `supportMode` is `towers`, `flown` or `ground` for a configured support. `supportColumns` counts occupied columns. A tower or flown header carries a fly bar, shackle and steel-core GAC Flex sling per occupied column. `supportPoints` are reference positions. |

`ctx.baseItems()` collects scene and manual inventory before generated cable and power items. `ctx.items()` includes generated requirements. Never call `ctx.items()` inside `requirements(ctx)` as that would recurse. Inventory records include `key`, `name`, `category`, `qty`, `owned`, `massKg`, `watts`, `va`, `brand`, `model`, `source`, `stockId` and `notes` where available.

`TSAVCable` and `TSAVPower` expose `requirements(ctx)` for inventory. The overview reads `issues(ctx)` from cable, power, PA, rigging and truck modules. Each issue has `level` set to `error` or `warn` and a readable `message`.

## Native and planner cables

Quick and Advanced start generate editable runs and ports when **Pre-run cables via stage right** is enabled. The event owns the pre-runs as part of its undo step. Planner links and inventory edits from before the build stay in place. `-TSAVCableQA` checks both modes, the stage-right trunk, motor drops, port ownership, persistence, undo/redo and manual routing with pre-runs off. It also saves `FOH-Cable-Practice.tsav`. After refreshing that file and the lighting example in `Docs/Guide`, run `preruns.test.js` with `TSAV_REFRESH_CABLE_CSV=1` once to refresh the accompanying schedule.

`plan.state.cable` is shared by `UTSAVCableSubsystem` and `TSAVCable`. Preserve unrelated state when editing it. Both windows use the same IDs. Native edits trigger `tsavwire`. The planner checks the event session and revision and sends `cableEdited` with its save. Reject stale changes or refresh the matching revision before editing further.

| Field | Contract |
| --- | --- |
| `ports` | Each entry has `id`, `deviceId`, a unique object-local `name`, free-text `type` and `direction` of `in`, `out` or `both`. Optional `dx`, `dy`, `dz` locate a socket. `TSAVCable.ports(ctx)` reads these records. |
| `runs`, `activeId` | A run has `id`, `name`, `color`, `from`, `to`, ordered `via` points, `direct`, `height`, `slack`, `loop` and `cables`. The active ID identifies the selected leg. Slack is a percentage. Loop length applies at each end. |
| Endpoints | `id` links to a device. Keep `name`, fallback world `x`, `y`, `z` and local offsets `dx`, `dy`, `dz`. Rotate horizontal offsets by the current device yaw and add the vertical offset to device height. Clear old socket assignments when changing devices. A free point has no device ID. |
| Cable line | `profile`, `qty`, optional `fromPortId`, `toPortId`, `fromPort`, `toPort`, `kgPerM`, `limit`, `maxAmps`, `channel`, `packed` and `extra`. Custom assemblies use `media` and `signal`. Port IDs link sockets. Labels support manual or older routes. |
| Derived paths | `TSAVCable.paths(ctx)` returns valid paths with route and endpoint IDs, name, color, world `points`, `routeM`, `requiredM` and cable details. The host sends these in `plan.paths`. A missing device or degenerate path needs repair before it contributes a pull. |

Each daisy-chain leg is a run. A shared `channel` groups passive signal lengths across legs. Chained DMX uses the same link ID. Inventory still counts each lead and quantity at its own pull length. A bundle shares a geometric path. The planner flags socket conflicts, reversed direction, missing connections and adapters for review.

`TSAVPower.analysis(ctx).chains` follows `ac`, `pc` and `true1` from source to receiver. It compares downstream loads against each lead's entered `maxAmps`. Partial ratings, grouped LED feeds, conflicting voltages, loops and parallel leads require review. Routing never creates a circuit assignment. Keep breaker patching separate.

## Verification

Use Node 22 or later from the project root. The Development package defaults to `Saved/Packages/TSAV59Show`.

```powershell
node --test Build/ShowPlannerTests/*.test.js
.\Build\Test-TSAVPackage.ps1 -Suite Events
.\Build\Test-TSAVPackage.ps1 -Suite Phase2
.\Build\Test-TSAVPackage.ps1 -Suite Production -Render
```

- `connectors.test.js` exercises rotated attachment points, connector compatibility, passive links, inventory, CSV and downstream power checks. `led-support.test.js` checks carried mass, hardware quantities, stock overrides and tower exclusions.
- `units.test.js` covers conversions and exports. Open `units-ui.html` to check live unit changes against a simulated Unreal connection. Check that an open dialog retains its labels until closed and that a display change leaves the saved measurements intact.
- Open `cable-ui.html`, `power-ui.html`, `loads-ui.html` and `truck.ui.html` locally as isolated browser tests. Check the result shown by each page. These fixtures bypass the Unreal connection.
- The Events suite checks stage contents and front fills. Phase2 covers shared units, wall support and hardware persistence. Production covers group aiming, PA angles, stage height changes, drape geometry, cable placement and planner integration. With `-Render`, look for `TSAV_WORKBENCH_PASS`, `TSAV_MAP_PASS` and `TSAV_PLANNER_WINDOW_PASS` under `Saved/NativePackageReview`. The wire map check requires two runs, four ports, two bends on the first run and the expected link IDs and labels in the embedded planner.
- For the separate bridge test, launch an isolated Development process with `-Unattended -NullRHI -TSAVPlannerQA -TSAVPlannerBridge` and a new `-UserDir`. Run `node Build/ShowPlannerTests/live.test.cjs <test-Saved-directory>` against the directory containing that process's `PlannerLocal.txt`. Check for `PLANNER_HTTP_PASS`. Create `StopPlanner.txt` in the same test directory to finish the native round trip. Keep the local session token private.

## PA coverage

The **coverage** tab reads world-space cabinet fronts in meters. The native speaker actor and preview both use local front -X. Each speaker provides **audioKind**, **cabinetHeight**, **cabinetDepth**, **cabinetWidth**, **tilt**, **jointAnglesDeg**, **cabinets**, **coverageKey**, **locked** and **coverageEditable**. Coverage settings are stored in the show plan. Position and angle edits are previews until applied.

POST to **/api/coverage** with the current session, revision, id, coverageKey, x, y, z, yaw, tilt and jointAnglesDeg. Stale geometry, locked objects, unsupported transforms, invalid angles and non-speakers are rejected. On acceptance the application creates a single undo step for position, orientation and all joint angles. Reload the scene after applying. Run **coverage-live.test.cjs** against the native bridge for geometry and conflict checks. **coverage-ui.html** exercises the controls with an isolated scene.
