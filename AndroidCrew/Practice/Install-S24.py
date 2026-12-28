"""Install only on one authorized USB Galaxy S24 Ultra and open a private test room."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
APK = HERE / "EPP-Crew-0.1.0.apk"
PACKAGE = "com.tenthson.crew"
TUNNEL = "tcp:8793"


def find_adb():
    sdk_dirs = [os.getenv("ANDROID_HOME"), os.getenv("ANDROID_SDK_ROOT"),
                r"C:\Program Files (x86)\Android\android-sdk",
                Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk"]
    for sdk in sdk_dirs:
        if sdk and (Path(sdk) / "platform-tools/adb.exe").is_file():
            return str(Path(sdk) / "platform-tools/adb.exe")
    binary = shutil.which("adb")
    if not binary:
        raise RuntimeError("Android SDK Platform Tools are missing. Use the APK directly or install Platform Tools.")
    return binary


def verify():
    expected, name = APK.with_suffix(".apk.sha256").read_text(encoding="ascii").split()
    if name != APK.name or hashlib.sha256(APK.read_bytes()).hexdigest() != expected:
        raise RuntimeError("APK checksum mismatch. Restore the original kit before installing.")


def attach(binary):
    port = os.environ.get("EPP_ADB_PORT", "5038")
    if not port.isdigit() or not 0 < int(port) <= 65535:
        raise RuntimeError("Invalid EPP_ADB_PORT.")

    def run(*args, timeout=15):
        result = subprocess.run([binary, "-P", port, *args], text=True, capture_output=True,
                                encoding="utf-8", errors="replace", timeout=timeout)
        if result.returncode:
            raise RuntimeError((result.stderr or result.stdout or "ADB command failed.").strip())
        return result.stdout.strip()

    print("Unlock the S24 Ultra and approve USB debugging on this PC when prompted.", flush=True)
    deadline = time.monotonic() + 90
    while True:
        rows = [line.split() for line in run("devices", "-l").splitlines()[1:]
                if line.strip() and not line.startswith("*")]
        usb = [row for row in rows if len(row) >= 2 and ":" not in row[0]
               and not row[0].startswith("emulator-") and not row[0].endswith("._tcp")]
        if len(usb) > 1:
            raise RuntimeError("Connect only the S24 Ultra by USB and try again.")
        if usb and usb[0][1] == "device":
            break
        if time.monotonic() > deadline:
            raise RuntimeError("No authorized phone. Check the USB cable, debugging setting and phone prompt.")
        time.sleep(1)
    # -d means USB only. Pin the verified USB transport for every following operation.
    token = next((part.split(":",1)[1] for part in usb[0] if part.startswith("transport_id:")), "")
    if not token.isdigit() or run("-d", "get-serialno") != usb[0][0]:
        raise RuntimeError("Unable to identify a single USB device. Update Platform Tools and reconnect.")

    def device(*args, **options):
        return run("-t", token, *args, **options)

    model = device("shell", "getprop", "ro.product.model")
    maker = device("shell", "getprop", "ro.product.manufacturer")
    if maker.lower() != "samsung" or not re.fullmatch(r"SM-S928[A-Z0-9]+(?:/DS)?", model.upper()):
        raise RuntimeError("The authorized phone is not a Galaxy S24 Ultra. Nothing installed.")
    print("Connected to Samsung", model, "running Android", device("shell", "getprop", "ro.build.version.release"))
    return device


def install(device):
    print("Installing EPP Crew 0.1.0. Confirm the installation on the phone if requested.", flush=True)
    output = device("install", "-r", str(APK), timeout=150)
    if "Success" not in output.splitlines():
        raise RuntimeError("Installation did not complete. " + output)
    package = device("shell", "dumpsys", "package", PACKAGE)
    if "versionName=0.1.0" not in package or "versionCode=1 " not in package:
        raise RuntimeError("Could not confirm the installed version.")
    launch = device("shell", "am", "start", "-W", "-n", PACKAGE + "/.MainActivity", timeout=40)
    if "Status: ok" not in launch:
        raise RuntimeError("Installed. Launch EPP Crew from the phone's apps.")
    time.sleep(2)
    if not device("shell", "pidof", PACKAGE):
        raise RuntimeError("The application stopped after launch.")
    print("Verified EPP Crew 0.1.0 installed and running.")


def tunnel(device, gui):
    def mapping():
        return [r.split()[-1] for r in device("reverse", "--list").splitlines()
                if len(r.split()) >= 2 and r.split()[-2] == TUNNEL]
    if mapping():
        raise RuntimeError("USB port 8793 is already in use. Close the earlier room or use Wi-Fi practice.")
    device("reverse", "--no-rebind", TUNNEL, TUNNEL)
    try:
        if mapping() != [TUNNEL]:
            raise RuntimeError("USB practice forwarding did not start.")
        print("Scan the practice QR code with EPP Crew, tap Connect and keep this window open.")
        gui(True)
    finally:
        if mapping() == [TUNNEL]:
            device("reverse", "--remove", TUNNEL)


def main():
    import Practice
    verify()
    if sys.argv[1:] == ["--check-kit"]:
        print("Verified APK and found Platform Tools at", find_adb())
        return
    if sys.argv[1:]:
        raise RuntimeError("Double-click Install-S24.cmd without arguments.")
    device = attach(find_adb())
    install(device)
    tunnel(device, Practice.gui)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        print("\nEPP Crew setup stopped.", exc)
        sys.exit(1)
