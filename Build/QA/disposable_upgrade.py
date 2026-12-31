"""Rehearse install, locked upgrade, upgrade, repair and removal in an empty QA profile.

Read-only by default. Use Python 3.10 x64 in a disposable Windows VM. Requires
operator verification of saved shows, since the production build omits QA commands.
"""
import argparse
import ctypes
import hashlib
import msilib
import os
from pathlib import Path
import subprocess
import tempfile
import winreg


NAME = "Event Production Planner"
FAMILY = "{37D85582-8D26-47BC-8053-965A27230A71}"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def product(path):
    db = msilib.OpenDatabase(str(path.resolve(strict=True)), msilib.MSIDBOPEN_READONLY)
    view = db.OpenView("SELECT `Property`,`Value` FROM `Property`")
    view.Execute(None)
    props = {}
    while row := view.Fetch():
        props[row.GetString(1)] = row.GetString(2)
    view.Close()
    require(props["ProductName"] == NAME and props["UpgradeCode"].upper() == FAMILY,
            f"Unexpected product or family {path}")
    return props["ProductCode"], props["ProductVersion"]


def installed():
    codes = []
    for i in range(100):
        code = ctypes.create_unicode_buffer(39)
        result = ctypes.windll.msi.MsiEnumRelatedProductsW(FAMILY, 0, i, code)
        if result == 259:
            return codes
        require(result == 0, f"Failed to enumerate installations ({result})")
        codes.append(code.value)
    raise RuntimeError("Too many related installations")


def fingerprint(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("previous", type=Path)
    parser.add_argument("current", type=Path)
    parser.add_argument("--run-in-disposable-profile", action="store_true")
    args = parser.parse_args()
    old, before = product(args.previous)
    new, after = product(args.current)
    require(old != new and tuple(map(int, before.split("."))) < tuple(map(int, after.split("."))),
            "Supply an older and a newer release in that order")
    print(f"Checked MSI pair {before} -> {after}. Upgrade family {FAMILY}.")
    if not args.run_in_disposable_profile:
        print("Read-only check complete. No Windows installation was changed.")
        return
    user = ctypes.create_unicode_buffer(257)
    size = ctypes.c_uint(len(user))
    require(ctypes.windll.advapi32.GetUserNameW(user, ctypes.byref(size)) and
            user.value.lower() in {"epp-upgrade-qa", "wdagutilityaccount"}, "Use an isolated QA account")
    root = Path(os.environ["LOCALAPPDATA"]) / "Programs/Tenth Son" / NAME
    require(not installed() and not root.exists(), "An existing installation must be preserved")
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                        r"Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders") as key:
        desktop, programs = [Path(winreg.QueryValueEx(key, k)[0]) for k in ("Desktop", "Programs")]
    shortcuts = [desktop / (NAME + ".lnk"), programs / "Tenth Son" / (NAME + ".lnk")]
    require(not any(p.exists() for p in shortcuts), "An existing shortcut must be preserved")
    evidence = Path(tempfile.mkdtemp(prefix="Planner-upgrade-", dir=Path.home()))
    print("Keep the MSI logs in", evidence)
    launcher = root / (NAME + ".exe")

    def run(label, action, target, expected=0):
        log = evidence / (label + ".log")
        result = subprocess.run(["msiexec.exe", action, str(target), "/qn", "/norestart",
                                 "DESKTOPSHORTCUT=1", "/l*v", str(log)], timeout=600)
        require(result.returncode == expected, f"{label} returned {result.returncode}. See {log}")
        return log

    def verify(code):
        require(installed() == [code] and launcher.is_file() and all(p.is_file() for p in shortcuts),
                "Unexpected installation count, launcher or shortcut")

    def review(instruction):
        print(instruction)
        subprocess.Popen([str(launcher)], cwd=root)
        require(input("After closing Planner, type PASS if verified: ").strip() == "PASS",
                "Operator verification not confirmed")

    run("install", "/i", args.previous.resolve())
    verify(old)
    show = evidence / "UpgradeQA.tsav"
    review(f"Create a new test show with a named camera. Save As {show}.")
    saved = fingerprint(show)
    with launcher.open("rb"):
        log = run("in-use", "/i", args.current.resolve(), 1603)
    raw = log.read_bytes()
    require(any("still open or in use" in raw.decode(enc, errors="ignore")
                for enc in ("utf-16-le", "utf-8")), "Failure did not come from the busy-file check")
    verify(old)
    run("upgrade", "/i", args.current.resolve())
    verify(new)
    require(fingerprint(show) == saved, "Upgrade modified the saved show")
    review(f"Reopen {show}. Verify the camera, rename it and save.")
    changed = fingerprint(show)
    require(changed != saved, "No edit was saved")
    run("repair", "/fa", new)
    verify(new)
    require(fingerprint(show) == changed, "Repair changed user files")
    review(f"Reopen {show} and verify the renamed camera. Close without saving.")
    run("remove", "/x", new)
    require(not installed() and not launcher.exists() and not any(p.exists() for p in shortcuts),
            "Removal left a registration, launcher or shortcut")
    require(fingerprint(show) == changed, "Removal changed user files")
    print("Install, busy guard, upgrade, repair, removal and project retention passed.")


if __name__ == "__main__":
    main()
