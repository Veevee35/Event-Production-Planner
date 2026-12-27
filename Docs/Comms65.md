# Crew network, audio and recovery in 6.5.0

Update the server kit, Windows desks and companion pages together. Back up the workspace before the update. Keep an independent way to reach the crew during a total outage. Use individual accounts and headphones. Rehearse on the actual network before opening doors.

## 106. Qualify every station

1. Sign in on each intended crew device. Keep the connected Planner views awake and visible. As administrator, open **Show Operations > Project & sync > Production server** on Windows or **Workstations** in the web companion.
2. Open **Network qualification** and choose **Test connected stations**. The host advertises a request on crew heartbeats for 60 seconds. Each participating view sends 20 small round trips, then eight 32 KiB transfers in each direction. At 15 views this is about 7.5 MiB of transfer payload in total. Schedule it outside live traffic.
3. Compare station names and short IDs against **Workstation readiness** and the crew roster. Each open view has its own ID. Background tabs, disconnected machines, client reviews and old software may be missing. Use **Refresh** to catch late results.
4. Investigate **Review** rows. The checks flag missed probes, a round-trip p95 over 150 ms, mean variation over 25 ms or no measured HTTP transfer in either direction. Variation is the mean absolute change between successive replies. The two Mbps figures measure application payload on the current connection, including request overhead in the elapsed time. Compare seats and retest a suspect one on a wired port.
5. Select **Export results** before a new test or host restart clears the in-memory reports. A clear row describes one short sample. Confirm full-duplex talk, text and a shared edit under real load. Use the longer rehearsal in Readiness63.md for a simulated load test.

### Optional packet loss check

HTTP misses count failed requests. Reliable delivery can hide individual packet loss. On a standalone host, add `--probe-port 8792` to the existing `python server.py serve` command. Choose a free UDP port and restrict access to the crew network. The listener uses the same IPv4 bind address as the host. The optional listener is disabled by default and unavailable on replicated workers.

On each PC to be checked, extract the matching kit. From that directory run the following command with the real host and certificate authority file. Omit `--ca root.pem` when the certificate is already trusted.

```text
python reliability65.py --server https://show.example:8791 --ca root.pem
```

Enter a crew key at the hidden prompt. The host supplies a short-lived ticket. The tool sends 80 echo packets of 384 bytes, nominally 20 ms apart. It reports missed round trips and timing to the console and the server. Open **Network qualification > Refresh** and look for a separate **UDP** row with the operator name and a temporary test ID. It has no transfer rate. Check firewall rules and routing if all packets are missing. The test measures the UDP path separately from intercom traffic over WebSocket.

## 107. Set the playback delay

Open **Crew channels > Join > Audio setup**. Begin with **Buffer** at 60 ms and **Per-speaker buffering** enabled. Use **Join voice**. Check the active count and target range while multiple people speak. Each receiver tracks the arrival timing of each stream. It adds delay quickly for bursts and relaxes one step after 90 steadier frames. The selected minimum and the 100 ms maximum bound each target. A small playback rate adjustment helps a continuous stream reach its target. These targets exclude capture, codec, network and output latency.

During a break, lower the minimum for faster response on a clean link or increase it to tolerate more variation. Changing buffering clears queued audio. Turning **Per-speaker buffering** off returns to one shared target. **Adaptive network** can still adjust that shared target, the Opus rate and the speed of background synchronization. Leave voice before changing Adaptive network. Disable both controls to try a fixed delay. Check **Line check & diagnostics** for persistent gaps or high latency.

## 108. Set up the microphone

Choose input, output, echo cancellation, noise suppression and automatic gain in **Audio setup** before joining voice. Choose **Enable mic** and leave talk closed. Under **Mic processing**, try **Speech preset**. Run **Line check & diagnostics > Test headset for 10 s** in headphones to hear a private check. Listen to soft words, ordinary calls and loud counts.

| Control | Rehearsal adjustment |
| --- | --- |
| Mic gain | Set the overall input level. Lower the physical preamp first if the input is already distorted. |
| Noise gate | Start at −48 dBFS. Lower it if soft words disappear. Move fully left to turn it off. |
| Compressor threshold and Ratio | The preset uses −18 dBFS and 3:1. Reduce the ratio if speech sounds flattened. The leftmost ratio disables compression. |
| Peak limiter | The preset caps output peaks at −3 dBFS. Use a lower ceiling if more headroom is needed. |
| Sidetone | Start at zero. During a planned transmission, raise it gradually to hear your own microphone locally. Use headphones to prevent feedback. |

The strip processes both browser and Windows microphone samples before encoding. Sidetone stops when transmission stops. **Reset strip** restores zero trim, gate and compression off, a −1 dBFS peak ceiling and no sidetone. The external hardware bridge bypasses this strip and uses its own trim. Review settings again after reloading the page.

## 109. Pair two trusted gateways

First set up the second gateway as described in Readiness63.md. Both listeners must lead to the same service. Use two HTTPS names with certificates trusted by every station. Each receives operator credentials, so restrict the pair to hosts under your control.

On **each worker**, add both flags to the existing `python server.py serve` command. Use the exact origins the crew will visit, without paths. Keep the cluster, witness and route-key settings in place.

```text
--gateway-origin https://crew-a.example:8791 --gateway-origin https://crew-b.example:8791
```

These flags allow the paired origins to reach the API and voice connection. Browser sign-in through one gateway offers the other automatically when the paired gateway option is selected. Desktop sign-in also recognizes the configured pair. If entering **Backup gateway (optional)** on Windows, use only the trusted second URL. Planner checks the service identity and account at sign-in and again before switching. Two routes to one running standalone process also share an identity. Independent copies of a database cannot act as a pair.

1. Sign in through the primary. Look for **Backup verified**. Fix any mismatch or unavailable route before relying on it.
2. In **Audio setup**, check **Rejoin audio** before joining voice. Confirm channel assignments and return audio on a test booking.
3. During rehearsal, interrupt the primary listener only. Allow time for detection and verification. Look for **Backup active** and the alternate address. Some browsers need a fresh **Join voice** gesture.
4. Verify the booking, latest revision and outstanding edits. Check interrupted actions directly at the destination before retrying. The gateway switch retries eligible reads and leaves uncertain commands such as a cue or hardware action for review.
5. Check the listening mix and confirm the microphone is off. Use **Enable mic** and deliberately reopen talk. Set up private calls, hardware routes and feeds again as needed. Restore the primary and test it in a planned break.

The switch runs inside a signed-in page. If the primary is unavailable before sign-in, open the secondary URL and sign in there. The pair provides another network path. Worker replication, witness availability and database recovery still depend on the server configuration.

## 110. Review an incident

As administrator, open **Incident recorder** next to Network qualification. Select **Refresh**, then find the time in UTC. The newest entries appear first. Use **Category** to isolate an event, then return to **All** for context.

| Category | Examples |
| --- | --- |
| Communications | Intercom joins, disconnects and dropped audio |
| Network | Failed checks, slow or missing heartbeats and gateway changes |
| Sync | An Operations station falling behind for over ten seconds or catching up |
| Hardware | A lost bridge, a missing device heartbeat or a player error |
| Operator | Server-accepted caller, clock, hardware and rehearsal actions |

Use the short station or booking reference when available. A station that closes normally can also stop reporting. A recorded command indicates server activity and cannot verify the physical output. Compare the device state and ask the operator before retrying.

**Export visible events** saves the current filter as CSV. Keep these files with restricted production records. The server retains up to 1,000 recent entries in the workspace database and groups repeated warnings. Writes run asynchronously, so a sudden shutdown can omit the last events. The recorder leaves out voice samples, message bodies and access keys.
