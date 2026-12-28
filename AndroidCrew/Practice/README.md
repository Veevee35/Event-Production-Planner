# Rehearse with a phone and a PC

Use this practice room to test real intercom, chat and cue acknowledgments without opening a production show. Both stations need headphones. Keep the QR code and desk key private. Starting again creates a new room with fresh keys.

## Start on a Galaxy S24 Ultra over USB

1. Extract the entire kit on the Windows PC. Leave the phone unlocked and connected with a data cable. Use Python 3.10 or newer with Tk and current Android SDK Platform Tools.
2. Double-click **Install-S24.cmd**. Approve USB debugging for this PC on the phone if prompted. Setup checks the APK checksum and phone model, installs EPP Crew without wiping app data, verifies launch and opens a temporary practice window. It never grants microphone or camera access. If the phone blocks installation, read the prompt before proceeding.
3. Tap **Scan pairing code** in EPP Crew, allow the camera, scan the square on the PC, confirm the loopback address and tap **Connect**. Use **Copy desk key & open portal** on the PC. Paste the key in the portal, sign in, open **Crew channels** and choose **Join voice**.
4. Keep the cable connected. Close the practice window to discard the room and remove its USB forwarding rule. ADB uses local port 5038. To reuse a running ADB server on another port set EPP_ADB_PORT before launching the installer.

For a phone-only tour open **Try offline rehearsal**. That mode simulates the crew and microphone. Use the live practice room below for a two-way test.

## Pair over Wi-Fi

1. Extract the entire Crew kit. Use Python 3.10 or later with Tk and Git for Windows with OpenSSL.
2. Put the phone and PC on the same private network. On the PC, run **Start-Practice.cmd**. Select the PC's address for that network and choose **Start practice**. If unsure, check the active adapter's IPv4 address using `ipconfig`.
3. On the phone, open **EPP Crew > Scan pairing code** and allow camera access. Scan the large square directly from this PC and tap **Connect**. The code contains the phone's practice key and a temporary certificate for this specific address. No certificate installation is required.
4. On the PC, choose **Copy desk key & open portal**. Paste into **Access key** and sign in. Select **Crew channels**, join and choose **Join voice**.

If the phone cannot connect, verify that the selected address is reachable and both devices are on the same network. Guest isolation or a firewall may prevent access. The practice host listens on TCP 8793 only on the selected adapter and makes no firewall changes.

## Manual USB alternative for a phone with EPP Crew already installed

With an authorized phone connected to this PC using Android Platform Tools, run the following from a terminal in this folder.

~~~bat
adb reverse tcp:8793 tcp:8793
Start-Practice.cmd --usb
~~~

Scan the pairing code and open the desk portal as above. USB practice uses the phone's forwarded loopback address. The PC portal has a separate loopback port in either mode.

## Check the room

- On each station, listen and talk on **Production**. Give the phone microphone access when prompted. Try simultaneous speech, release talk and confirm the microphone turns off.
- Send a channel message, then a direct message to **FOH desk**. Test a private Whisper call with the desktop station.
- On the phone, select **Camera** under **Show cues** and acknowledge the opening standby. Confirm the PC shows **Acknowledged**. Choose **Go** on the PC, then **Standby** for the walk-on. Keep the phone online and assigned to Camera for subsequent calls.
- Stop practice on the PC to end both connections and discard the temporary room. If using USB, remove the forwarding rule with `adb reverse --remove tcp:8793`.

The host supplies a temporary field guide, two technician accounts and sample calls. Use the separate video return tool to supply camera pictures.

## Verify the kit

Run `Start-Practice.cmd --self-test` for loopback-only HTTP and HTTPS tests. The two published technician keys, cue acknowledgments, QR generation and cleanup run in a fresh temporary directory. In a source checkout, install Segno 1.6.6 or put its original wheel inside this folder's `lib` directory. The packaged kit includes that wheel and the original 6.8.0 PlannerServer.zip.
