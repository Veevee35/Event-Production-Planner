"""Verify a staged Windows release, without installing or updating any files in it.

python -B Build/QA/native_installer.py --release-root Saved/WindowsRelease \
    --previous path/to/previous.msi

The release root must contain Stage/<version> and Release/<version>.
Requires Windows, Node, 64-bit Python 3.10 with msilib and ~3 GB scratch space.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[2]


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def verify_sources(manifest):
    hashes = {}
    for row in manifest:
        path = Path(row["path"])
        if path in hashes:
            raise ValueError(f"Duplicate installer entry: {path}")
        if ("saved" in (part.lower() for part in path.parts)
                or path.suffix.lower() in {".log", ".draft", ".bak", ".fbx", ".obj", ".glb", ".gltf"}
                or (path.suffix.lower() == ".tsav" and path.as_posix() not in {
                    "Guide/FOH-Cable-Practice.tsav", "Guide/Scene-Stack-Practice.tsav"})):
            raise ValueError(f"Unexpected project or private file in release: {path}")
        hashes[path] = row["sha256"]
    expected = {}
    for name in ("ShowPlanner", "ShowFixtures"):
        folder = ROOT / "Build" / name
        for source in folder.iterdir():
            if source.is_file():
                expected[Path(name) / source.name] = sha256(source)
    # The large mesh binary is reconstructed from the tracked geometry blocks.
    mesh = Path("ShowFixtures/Models.bin")
    reference = json.loads((ROOT / "Build/ShowFixtures/Geometry/manifest.json").read_text())
    if mesh in expected and expected[mesh] != reference["sha256"]:
        raise ValueError("The local fixture model pack is out of date")
    expected[mesh] = reference["sha256"]
    changed = [str(p) for p in expected if hashes.get(p) != expected[p]]
    if changed:
        raise ValueError(f"Installer differs from checkout: {', '.join(changed)}")
    print(f"Matched {len(expected)} planner and fixture source files to the release manifest.")
    return hashes


def check_examples_and_server(stage, hashes, mirror):
    payload = stage / "Payload"
    for name in ("Guide/Scene-Stack-Practice.tsav", "Guide/FOH-Cable-Practice.tsav",
                 "Guide/FOH-Cable-Practice.csv", "ShowServer/PlannerServer.zip"):
        if sha256(payload / name) != hashes[Path(name)]:
            raise ValueError(f"Staged file differs from the MSI manifest: {name}")
    subprocess.run(["node", "--test", ROOT / "Build/ShowPlannerTests/preruns.test.js"], check=True,
                   cwd=ROOT, env=dict(os.environ, TSAV_GENERATED_GUIDE=str(payload / "Guide"),
                                      TSAV_REFRESH_CABLE_CSV="0"))
    kit = mirror / "source.zip"
    for script in ("AndroidCrew/bundle.py", "AndroidCrew/Practice/Practice.py"):
        if sha256(payload / "ShowServer/PlannerServer.zip") not in (ROOT / script).read_text(encoding="utf8"):
            raise ValueError(f"Stale Android practice-kit fingerprint in {script}")
    subprocess.run([sys.executable, "-B", ROOT / "Build/Pack-Server.py", kit], check=True, cwd=mirror)
    # Compare decompressed content so a different compression library is harmless.
    with zipfile.ZipFile(payload / "ShowServer/PlannerServer.zip") as old, zipfile.ZipFile(kit) as new:
        if sorted(old.namelist()) != sorted(new.namelist()) or any(
                old.read(name) != new.read(name) for name in new.namelist()):
            raise ValueError("The shipped server kit differs from the working copy")
        print(f"Matched {len(new.namelist())} shipped server kit entries.")


def run(args):
    version = (ROOT / "Build/Installer/version.txt").read_text(encoding="utf-8-sig").strip()
    game = (ROOT / "Config/DefaultGame.ini").read_text(encoding="utf-8-sig")
    if f"ProjectVersion={version}" not in game.splitlines():
        raise ValueError("Project and installer versions disagree")
    root = args.release_root.resolve()
    stage = root / "Stage" / version
    msi = root / "Release" / version / f"Event-Production-Planner-{version}-Win64.msi"
    checksum = msi.with_suffix(".msi.sha256").read_text(encoding="ascii").split()
    if checksum != [sha256(msi), msi.name]:
        raise ValueError(f"Incorrect installer checksum or filename: {msi}")
    hashes = verify_sources(json.loads((stage / "manifest.json").read_text(encoding="utf-8-sig")))
    scratch = ROOT / "Saved/QA"
    scratch.mkdir(parents=True, exist_ok=True)
    # verify.py writes a checksum, opens a temporary target for costing, and
    # unpacks the embedded cabinet. Keep all of this in a disposable mirror.
    with tempfile.TemporaryDirectory(prefix="msi-", dir=scratch) as temp:
        mirror = Path(temp)
        check_examples_and_server(stage, hashes, mirror)
        copy = mirror / msi.name
        shutil.copyfile(msi, copy)
        files = mirror / "Stage" / version
        files.mkdir(parents=True)
        for name in ("manifest.json", "Runtime.cab", "Planner.ico", "SetupLogo.ico", "UpgradeGuard.dll"):
            shutil.copyfile(stage / name, files / name)
        subprocess.run([sys.executable, "-B", ROOT / "Build/Installer/verify.py", copy,
                        *(p.resolve() for p in args.previous)], check=True, cwd=mirror,
                       env=dict(os.environ, TSAV_RELEASE_WORK=str(mirror)))
        if copy.with_suffix(".msi.sha256").read_text(encoding="ascii").split() != checksum:
            raise ValueError("Verified MSI does not match the original checksum")
    print(f"Verified {msi.name} and {len(args.previous)} previous installer(s) without installation.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-root", type=Path, default=ROOT / "Saved/WindowsRelease")
    parser.add_argument("--previous", type=Path, action="append", default=[])
    run(parser.parse_args())
