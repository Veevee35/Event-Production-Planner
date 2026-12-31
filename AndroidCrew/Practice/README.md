# Connect EPP Crew to the Windows planner

In Event Production Planner 6.10.1, open **Crew** in the 3D viewer. Use EPP Crew 0.3.0 on Android. Choose a test booking for your first run. The built-in host stores crew data for that booking on this PC. For a temporary room with sample cues, use [standalone practice](#standalone-practice).

## Connect a Galaxy S24 Ultra by USB

1. Extract the entire kit on a Windows PC with Python 3.10 or newer and Android SDK Platform Tools. Connect one unlocked Galaxy S24 Ultra with a USB data cable. Enable USB debugging and approve this PC on the phone.
2. Double-click **Install-S24.cmd**. It checks the APK checksum and phone model, installs or updates EPP Crew, verifies launch and forwards the phone's TCP port 8793 to the PC. It leaves microphone and camera permissions for you to grant in the app. The installer can exit once forwarding is ready. Keep the cable connected.
3. Open **Crew** in the 3D viewer and select a local booking. Select **USB** under **Phone connection** and click **Start server**. The phone address should be `http://127.0.0.1:8793`.
4. Select **Pair phone**. Give the operator a name and access duration, select at least one channel and check **Allow this person to start Whispers** if needed. Choose **Create pairing code**. Each operator needs a separate account.
5. On the phone, tap **Scan pairing code** and allow camera access. Scan the QR on the trusted PC or a printed card from your crew lead. Alternatively, [paste the email invitation](#use-a-personal-email-invitation). Check the server address and tap **Connect**. Close the QR dialog on the PC and keep each code private.
6. In the planner, open **Crew channels** and join voice on a channel shared with the phone. Use a headset at each station. Test the microphone, messages and monitoring below.

On Windows 6.9.0 the server is under **Event calendar > Crew server**. Use Windows 6.10.1 for reusable printed cards and email invitations. If the planner is connected to an existing production server, use that server's booking and assigned personal key. Local hosting and phone pairing are for local bookings.

## Use a personal email invitation

1. On the PC, use **Copy info** in the operator’s pairing window. Paste it into a private email to that person. Anyone with this code can join as that operator until it expires or you revoke access.
2. On the phone, copy the whole invitation, including the block between braces. Copy only one invitation at a time. In EPP Crew, tap **Paste pairing info**. If the clipboard is unavailable, paste the invitation directly into **Crew access key**.
3. Confirm the address with your crew lead before you tap **Connect**. Use **Clear pairing info** if it’s wrong. Clear your clipboard after connecting. Sending an invitation by email still requires a connection to the show network or a working USB tunnel.

## Connect over Wi-Fi or a private LAN

Install the APK on the phone, then put both devices on the same trusted private network. In **Crew**, select the PC's **Wi-Fi / LAN** address instead of USB and start the server. Follow steps 4 through 6. The QR code includes a certificate for this particular host. No system certificate installation is needed. Reserve a stable PC address before printing cards. Print the full QR and its white border at high quality. Fill most of the scanner with the entire code and avoid glare. After restarting the built-in server on the same PC, Windows account, booking and address, rescan your card or paste the same invitation until access expires or is revoked. If the address changes, ask the lead for updated pairing details.

If a phone cannot join, check the network, selected PC address and whether network isolation or a firewall blocks TCP 8793. USB forwarding is unnecessary for Wi-Fi. Do not share a QR code or a crew key with another operator.

## Check the room

- On the beltpack, switch **Listen** on and arm **Talk** for a shared channel. Allow microphone access, then hold to talk while the desk speaks back. Release and verify that the microphone is off. **Latch** keeps the microphone open until muted.
- Open **Whisper** on the beltpack. Hold the button beside one person's name. Only that person should hear your mic while everyone you monitor stays audible. Double-tap the same button to latch, then tap it once to mute. Check **Receive whispers** on both stations and **Allow Whisper** for the sender if the button is missing. A separate **Private call** pauses channel audio.
- Use **Messages** to send a channel message and a direct message. In **Cues**, select the department being called. Use **Show caller** on the PC to issue a standby, then acknowledge it on the phone.
- For 3D pictures, open the matching design, select a **Camera switcher** in **Crew** and turn on **Rehearsal mode**. Keep the Crew window and room open. In EPP Crew, select **Monitor**. Leave external source addresses empty to use the linked Program, Preview and Multiview. These silent, low-frame-rate pictures are for checking the rehearsal. See the Video folder for external source options.

## Finish or reconnect

Turn off **Rehearsal mode** to end pictures. Choose **Stop server** to disconnect the hosted crew. Stopping the built-in server retains the booking's crew database. Use **Crew access** to change channel assignments and Whisper permission or revoke accounts you no longer need. Revoke a lost or misdirected code immediately.

USB setup uses ADB server port 5038. Set `EPP_ADB_PORT` before running setup if you already use a different ADB server. The installer reuses a matching rule and leaves conflicting rules unchanged. If USB forwarding disappears after reconnecting, rerun **Install-S24.cmd** or restore the rule from a terminal with the one authorized phone connected.

~~~bat
adb -P 5038 -d reverse --no-rebind tcp:8793 tcp:8793
~~~

Remove a rule you created when you finish testing. Use the same ADB server port as setup.

~~~bat
adb -P 5038 -d reverse --remove tcp:8793
~~~

## Standalone practice

For a phone-only tour, choose **Try offline rehearsal**. Crew, audio and pictures are simulated.

For a real two-station test without the Windows planner, stop any other host on port 8793 first. The included practice window needs Python 3.10 or newer with Tk. It creates a temporary booking, a field guide, two technician accounts and sample cues.

- **USB** - Run `Install-S24.cmd --practice` from a terminal in the extracted kit. With an existing installation and working USB forwarding, run `Start-Practice.cmd --usb` instead.
- **Wi-Fi** - Install Git for Windows with OpenSSL. Run **Start-Practice.cmd**, select the PC's private adapter address and click **Start practice**.

Scan the practice QR on the phone and tap **Connect**. On the PC, choose **Copy desk key & open portal**, paste into **Access key**, sign in and join **Crew channels** with **Join voice**. Select **Camera** in the phone's **Cues** tab. Acknowledge the standby, check for **Acknowledged** on the PC, then choose **Go** followed by **Standby** for the next cue.

This temporary room has no linked 3D switcher. Stop practice to discard it. Closing the practice window removes a forwarding rule created by `Install-S24.cmd --practice` and preserves any rule it reused.

## Verify the kit

Use `Install-S24.cmd --check-kit` to verify the APK checksum and locate Platform Tools without connecting a phone. Run `Start-Practice.cmd --self-test` for standalone loopback HTTP and HTTPS checks, QR generation, cue acknowledgments and cleanup. The source checkout needs Segno 1.6.6 installed or its wheel in the practice folder's `lib` directory. The packaged kit includes that wheel and the matching PlannerServer.zip.
