# EPP Crew for Android

EPP Crew 0.3.0 is a separately signed Android test app for Event Production Planner. Use the phone for voice, messages, cue acknowledgments and monitoring. Edit the 3D room, run the switcher and administer crew access on Windows.

## First run

1. Use [the Galaxy S24 Ultra walkthrough](Practice/README.md) to run **Install-S24.cmd** from the extracted kit. It checks the phone, installs the APK and sets up forwarding on USB port 8793. Leave the cable connected.
2. In Event Production Planner 6.10.1, open **Crew** from the 3D viewer. Select a local booking and start the server on **USB**. For wireless pairing choose the private **Wi-Fi / LAN** address shared with the phone. Select **Pair phone**, assign channels and choose whether that operator can initiate Whispers.
3. Choose **Scan pairing code** on the phone for an on-screen or printed QR. For email, use **Copy info** on the desk and send the invitation privately to the assigned operator. They can copy it on their phone and tap **Paste pairing info**. Check the server address, then tap **Connect**.
4. In the planner, join **Crew channels** for desk audio. Select the camera switcher and turn on **Rehearsal mode** to share the 3D pictures.

Use a separate code for each operator. After a server restart, the same invitation works on the original PC, Windows account, booking and address until it expires or is revoked. Reserve the PC’s LAN address before printing. The phone reads the clipboard only when asked and keeps pairing details in memory. Keep printed cards and emails private and clear your clipboard afterward.

For an existing production server, use its trusted HTTPS origin and your personal access key. An assigned technician needs a published field guide. Planners can choose a show. Scan codes only from a trusted desk. The app keeps keys and monitor addresses in memory. Disconnect to clear the phone session. Stopping the built-in server leaves the local crew database on the PC.

For a phone-only tour, **Try offline rehearsal** simulates moving patterns, crew and sample cues without using the mic. For a temporary two-station room, run `Install-S24.cmd --practice`. This standalone room has sample cues and no linked 3D switcher.

## Using the beltpack

- **Listen** and **Talk** select independent destinations. Arm multiple channels or all eligible channels. Arming sends no voice. Give microphone access when needed, then hold to talk or tap **Latch** for hands-free duplex. Use headphones at both stations. Check permissions and output in the settings icon. A headset hook delivered to the foreground app can key a group mic. Headset button behavior depends on Android and the headset.
- The microphone starts off. Hold releases on backgrounding. Locked-screen talk requires separate opt-in, notifications and a latched mic. Use the active notification to mute or disconnect. Test audio focus changes, headset removal, screen lock, battery management and reconnection before relying on this on a show. A dropped connection should return muted.
- In **Beltpack > Whisper** or a direct message, hold **Whisper** beside one person. Your microphone goes only to that person while your channel and program returns continue. Release to mute. Double-tap the same key to latch and tap once to mute. Channel talk stays muted afterward. Both ends need **Receive whispers** on and a shared assignment. Use **Crew access > Allow Whisper** on Windows to control who can initiate. Turning this permission off still allows incoming Whispers.
- In **Messages**, switch between channel and direct text. **Private call** is a separate invitation that pauses channel audio. Older servers with no one-way Whisper support show **Crew** and private calls only. Priority and assignments follow server permissions.
- **Mix** controls listen levels and available program audio. IFB interrupts lower the program level. **Cues** tracks the selected department and lets the crew acknowledge a standby.
- [Monitor setup](Video/README.md) covers automatic Program, Preview, Camera and Multiview pictures from the linked Windows rehearsal. External HTTPS returns and the Windows NDI adapter are optional. Picture and intercom delay can differ.

## Build and verify on Windows

Use Python 3.10+, a JDK 21, Android SDK platform 36 and build-tools 37.0.0. Set ANDROID_HOME and JAVA_HOME or pass --sdk and --jdk. Run these commands from the repository root.

~~~powershell
python -B AndroidCrew/build.py
python -B AndroidCrew/tests/protocol/run.py --lib AndroidCrew/out/lib --jdk "$env:JAVA_HOME"
python -B AndroidCrew/tests/test_install.py
javac --release 8 -encoding UTF-8 -cp "$env:ANDROID_HOME/platforms/android-36/android.jar" -d AndroidCrew/out/mixer AndroidCrew/src/com/tenthson/crew/CrewAudio.java AndroidCrew/tests/MixerTest.java
java -ea -cp AndroidCrew/out/mixer com.tenthson.crew.MixerTest
node AndroidCrew/tests/ui.cjs
python -B AndroidCrew/Video/test_video.py
node AndroidCrew/Video/test-monitor.cjs
~~~

The build verifies Maven hashes and signs with a local test key. Keep the signing directory private and reuse it for updates. Use a new version name and increasing version code for subsequent builds. The APK uses a bundled UI, native microphone and playback, and an Android foreground service. No remote page receives a JavaScript bridge. Android 9 is the minimum version and a current Android System WebView is required. Test on hardware before production use.

The UI checks use Playwright with Chromium. Video tests also use Pillow. The protocol tests use two JVM sessions, mock audio devices and an isolated Planner server. The mixer test checks 15 simultaneous synthetic PCM streams. The installer tests use simulated ADB responses. These checks cannot validate phone drivers, the camera, microphone, hardware audio routes or 15 users on a live network.

## Package the PC test kit

Place the published Segno 1.6.6 wheel in AndroidCrew/out/lib with the command below. Supply the matching PlannerServer.zip for standalone practice. The kit builder checks both digests and packages an explicit list of files. The USB installer uses Android Platform Tools and Python. Standalone practice needs Tk and its Wi-Fi mode also needs OpenSSL.

~~~powershell
python -m pip download segno==1.6.6 --only-binary=:all: --no-deps -d AndroidCrew/out/lib
python -B AndroidCrew/bundle.py --server "PATH-TO-PACKAGE/ShowServer/PlannerServer.zip" --out AndroidCrew/out/kit
AndroidCrew/out/kit/Install-S24.cmd --check-kit
AndroidCrew/out/kit/Start-Practice.cmd --self-test
~~~

The phone build includes OkHttp, Okio and jsQR. The in-app notices include their license. The Windows kit retains Segno's license in its original wheel. No NDI software or production credentials are packaged.
