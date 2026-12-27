# Engineering tools in Event Production Planner 6.1.0

Open **Show planner > Engineering** from a room. Keep an original project copy while comparing setups. Save the event to retain studies, field readings and alternatives. The server shares Operations and coordinated layout changes. The engineering study library belongs to the room project on its host.

## Compare two designs

1. Set current on-hand quantities, service counts, other reservations and cross-rent unit rates under **Inventory**. Use the same rental period for every rate.
2. Under **Design options**, name the first configuration and add its labor and other costs in dollars. Choose **Capture current design**.
3. Edit the stage, lights, speakers or video equipment in the room. Choose **Refresh room**, enter a new name and choose **Capture as new**. Use **Update from room** only when replacing an option.
4. Choose a saved option and a baseline. **Compare selected** shows both footprints inside the current room, differences by product and an equipment cost comparison. The current room baseline uses zero additional costs. Use two saved options to compare labor. Missing rates count as zero and appear as warnings. **Export comparison CSV** keeps the item-level differences.
5. Save the current configuration before recalling another. Stop playback, disarm Art-Net and coordinate with other design desks. Review the number of objects that will be replaced and removed. Confirm the selection and use **Recall ... in 3D**. Undo or redo in the main window.

A design stores up to 2,000 unlocked native stage assemblies, drapes, F34 rigs, DMX fixtures, PA products, projection screens, LED walls and confidence monitors. The shared venue, seating, cameras, imported models, locked objects, event builder defaults, cue data and cable assignments remain in place. A locked ID conflict blocks a recall. Recheck placement, addressing, sightlines, cable endpoints, cues and **Change impact** after switching. Coordinate a new common room file when actor membership changes. Live layout updates move existing objects.

The estimate multiplies unmet quantities by current cross-rent rates and adds each option's other costs. It excludes common equipment, earlier rental orders, taxes and operational costs you have not entered. Inventory edits affect every comparison. The cost preview does not reserve equipment or issue an order.

## Register a venue survey

Export scan vertices as ASCII XYZ, PTS or PLY up to 32 MB, or CSV up to 8 MB. Convert proprietary LiDAR, binary PLY and photogrammetry files to an ASCII vertex list first. PLY must put the vertex element before any faces. In a CSV use named x, y and z columns or put XYZ first. Sample units can be millimetres, feet or a uniform photogrammetry scale.

1. In **Survey**, choose the file type and **Load point cloud**. Keep the original file. Planner saves a deterministic reference sample of up to 18,000 points and includes coordinate extrema.
2. Choose **Plan**, **Front** or **End**, set the active landmark and click the source plot. Alternatively enter its sample number. Use A as a reference, B at the far end of a measured baseline and C well away from that line.
3. Enter the three known room coordinates in the displayed units. A fixes the origin. AB establishes uniform scale and direction. C orients the plane and checks the fit. Use **Reflect across ABC** if the scan and room use opposite handedness.
4. Choose **Check fit**. Verify C residual and independently check another length. The top view draws the existing room perimeter as a dashed rectangle. **Save registration** requires the residual to be within tolerance.
5. Click opposite corners of a physical obstruction on the registered view or type the sample numbers. Check the displayed spans and choose **Add measured obstacle**. Review the axis-aligned envelope in **Obstacles**. The minimum thickness is 5 cm and acoustic loss starts at 0 dB. Routing and projection studies use the box. Sound studies use it once you supply a loss.
6. **Export registered sample CSV** writes transformed coordinates with unit labels and landmark identifiers.

The survey is a planning reference. Use the normal venue model import process for a textured room or physical collision mesh. A three-point fit can hide survey errors elsewhere in a room.

## Simulate projection

Place a projection screen and its lens in the 3D room. Under **Projection**, choose that screen and the correct lens profile. Verify body, format and compatibility. The example brightness and throughput are editable assumptions. Enter the manufacturer's axis limits if blank. Enter a custom reference when overriding optics.

- **Throw** uses perpendicular lens distance divided by the full illuminated raster width. The study covers the active tile with the specified aspect ratio and flags masking when the raster overfills it.
- **Shift** expresses image movement as percentages of full raster width and height. A positive result moves the image toward the screen's local right or up. Real horizontal and vertical limits may interact. Verify combined shift against the body chart.
- **Blend** supports one to eight horizontal tiles. Overlap is a percentage of the active tile width. The default layout repeats the native lens offset at each tile center. To check actual rigging locations, supply one world XYZ lens position per projector in the displayed units.
- **Illuminance** divides delivered lumens by full raster area. On-axis luminance uses screen gain and a diffuse-screen approximation. Blends assume complementary light output. Ambient light, black level, edge falloff and actual blend curves need on-site checks.
- **Trace projection** tests 32 × 16 rays per tile against equipment envelopes and wall, balcony and obstacle zones. Optionally include imported venue collision geometry. Orange marks blocked samples. Audience movements and obstruction details smaller than the sample grid can be missed.

**Save study** stores the configuration on that screen. **Export projection CSV** includes the lens coordinates, warnings and estimated affected percentages. Verify projected shadows with the physical rig.

The preset data uses Epson's [ELPLM08](https://epson.com/Accessories/Projector-Accessories/Middle-Throw-Zoom-Lens-%231-%28ELPLM08%29/p/V12H004M08) and [ELPLW08](https://epson.com/Accessories/Projector-Accessories/Wide-Throw-%233-Zoom-Lens-ELPLW08/p/V12H004W08) product tables and Panasonic's [G02 lens reference](https://docs.connect.panasonic.com/projector/download/catalog/pdf/LensQR-G02.pdf). The Panasonic PT-RZ120 WUXGA entries provide throw ranges. Supply the applicable shift envelope separately.

## Coordinate wireless equipment

In **Wireless RF**, add a link manually or use **CSV template**. Use one row per link and a unique channel name. The following rows illustrate file format only.

```csv
name,type,mhz,model,tx,rx,antenna,port,path,battery,start,minutes,note
Lectern,Mic,510.000,Example,T1,R1,Rack A,1,Stage left,A1,09:00,240,Spare ready
Stage manager,Intercom,511.000,Example,T2,R2,Rack A,2,Stage right,B2,09:15,180,Check feed
```

Use Mic, IEM or Intercom. Enter up to three decimal places in MHz. **Import coordination CSV** previews the merged list before appending. Choose your spacing, two-transmitter third-order guard, excluded bands and early battery change reserve. Enter one exclusion range per line with a hyphen. **Save criteria and check all** screens all links together, flags distribution port reuse and lists battery calls in order. Times use a common local show day with an indicator when a battery continues past midnight.

**Export links CSV** provides a reusable channel file. **Export field list** includes findings and battery calls. Source frequencies and thresholds from a local survey and your coordination system. This worksheet does not allocate spectrum, determine legal availability, evaluate every interference product or command transmitters.

## Compare field measurements

1. Configure and enable each measured cabinet group under **Sound**. Enter the frequency response at each measured band. Confirm gain, delay, reference level, listener height, timing reference and sound speed. Use the same path loss and coherent or independent summation settings as the intended prediction.
2. In **Measured audio**, identify the site, instrument and date. Select all enabled groups for a system comparison or one group for an isolated test.
3. Choose **Listener template** or import your instrument readings as CSV. Each row uses either a 1-based listener number or absolute microphone XYZ in metres. Enter frequency in Hz, measured dB SPL and first arrival in milliseconds. Use up to 2,048 rows and 64 bands per set.

```csv
label,x,y,z,seat,hz,spl,arrivalMs
First seat,,,,1,1000,84,24.1
Front of house,-8.5,0,1.4,,1000,80,29.8
```

4. Choose **Compare**. Positive level error means the measurement is louder. Positive timing error means it arrived later. Check each discrepancy and reference. **Save comparison** keeps the observations. Compare again after an equipment or model change.
5. For an isolated source, review suggested gain and delay based on the median signed offsets. Edit the values if necessary, confirm review and choose **Apply to this model**. The worksheet records the prior and new values. This calibrates a prediction without controlling a processor or loudspeaker. Confirm system alignment with field measurements.
6. **Export comparison CSV** includes each measured and predicted value, its difference and the tolerance finding.

## Developer verification

Run `node --test Build/ShowPlannerTests/engineering-tools.test.js Build/ShowPlannerTests/engineering.test.js` and `node Build/ShowPlannerTests/engineering-tools-browser.cjs` with Playwright Chromium. The latter uses in-memory test data. The Unreal Development switches `-TSAVPlannerQA -TSAVVariantQA` exercise native capture, stale preview refusal, recall, undo and redo. For the JSON round trip launch a separate disposable Development scene with `-TSAVPlannerQA -TSAVPlannerBridge -Unattended -NullRHI` and a fresh temporary user directory. Run `node Build/ShowPlannerTests/alternatives-live.test.cjs <test-saved-folder>`. No production booking or actual room is required.
