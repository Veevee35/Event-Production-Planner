# EPP Crew for Android

Version 0.1.0 is a separately signed phone test for Event Production Planner 6.8.0. This is a crew endpoint for an existing show. Editing the 3D room, running the switcher and publishing the crew guide stay on the computer. The Windows MSI and Planner server are unchanged.

## First run

See [the phone and PC walkthrough](Practice/README.md) for the Galaxy S24 Ultra USB installer and two-station practice window. For a quick phone-only tour choose **Try offline rehearsal**. The rehearsal displays moving patterns, simulated crew and sample cues. It does not transmit microphone audio.

On a real booking, use your HTTPS Production server origin and personal crew access key. The server must have a certificate trusted by the phone. An assigned technician needs a published field guide. Planners can choose a show. The temporary certificate shown by the practice QR works only for that room. Scan codes directly from a trusted desk. The app keeps keys and monitor addresses in memory. Disconnect to clear the session.

## Using the beltpack

- **Listen** and **Talk** select independent destinations. Arm multiple channels or all eligible channels. Arming sends no voice. Give microphone access when needed, then hold to talk or tap **Latch** for hands-free duplex. Use headphones at both stations. Check permissions and output in the settings icon. A headset hook delivered to the foreground app can key a group mic. Headset button behavior depends on Android and the headset.
- The microphone starts off. Hold releases on backgrounding. Locked-screen talk requires separate opt-in, notifications and a latched mic. Use the active notification to mute or disconnect. Test audio focus changes, headset removal, screen lock, battery management and reconnection before relying on this on a show. A dropped connection should return muted.
- In **Messages**, switch between channel and direct text. Invite a peer to **Whisper**. Both ends must join the call. Key the mic for the private conversation. End the call before resuming channel talk. Priority and assignments follow server permissions. Configure channels and crew access at the planner.
- **Mix** controls listen levels and available program audio. IFB interrupts lower the program level. **Cues** tracks the selected department and lets the crew acknowledge a standby.
- [Monitor setup](Video/README.md) covers Program, Preview, Camera, tally, multiview zoom and the optional NDI receiver on Windows. Live pictures require a separate video return. The crew server distributes tally and intercom. Network, encoder and audio delays can differ.

## Build and verify on Windows

Use Python 3.10+, a JDK 21, Android SDK platform 36 and build-tools 37.0.0. Set ANDROID_HOME and JAVA_HOME or pass --sdk and --jdk. Run these commands from the repository root.

~~~powershell
python -B AndroidCrew/build.py
python -B AndroidCrew/tests/protocol/run.py --lib AndroidCrew/out/lib --jdk "$env:JAVA_HOME"
python -B AndroidCrew/tests/test_install.py
node AndroidCrew/tests/ui.cjs
python -B AndroidCrew/Video/test_video.py
node AndroidCrew/Video/test-monitor.cjs
~~~

The build verifies Maven hashes and signs with a local test key. Keep the signing directory private and reuse it for updates. Use a new version name and increasing version code for subsequent builds. The APK uses a bundled UI, native microphone and playback, and an Android foreground service. No remote page receives a JavaScript bridge. Android 9 is the minimum version and a current Android System WebView is required. Test on hardware before production use.

The UI checks use Playwright with Chromium. Video tests also use Pillow. The protocol tests use two JVM sessions, mock audio devices and an isolated Planner server. The installer tests use simulated ADB responses. They cannot validate phone drivers, the camera, microphone, hardware audio routes or mobile network performance.

## Package the PC test kit

Place the published Segno 1.6.6 wheel in AndroidCrew/out/lib with the command below. Supply the unmodified PlannerServer.zip from the 6.8.0 Windows package. The kit builder checks both digests and packages an explicit list of files. For the USB installer use the extracted kit on a PC with Android Platform Tools, Python and Tk. Wi-Fi practice also needs OpenSSL.

~~~powershell
python -m pip download segno==1.6.6 --only-binary=:all: --no-deps -d AndroidCrew/out/lib
python -B AndroidCrew/bundle.py --server "PATH-TO-6.8.0/ShowServer/PlannerServer.zip" --out AndroidCrew/out/kit
AndroidCrew/out/kit/Install-S24.cmd --check-kit
AndroidCrew/out/kit/Start-Practice.cmd --self-test
~~~

The phone build includes OkHttp, Okio and jsQR. The in-app notices include their license. The Windows kit retains Segno's license in its original wheel. No NDI software or production credentials are packaged.
