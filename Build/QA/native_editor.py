"""Read-only compatibility check for an already built Windows Editor target.

Pass --engine D:/UE_5.9 for the native editor. Pass --engine C:/UE_5.8
--superstage for the optional vendor setup. Never launches or rebuilds UE.
Exit 2 means the editor test prerequisites could not be verified.
"""
import argparse
import json
from pathlib import Path
import subprocess

from editor_workspace import MIRROR, PLUGINS, digest, project as mirrored_project, sources, vendor_files


ROOT = Path(__file__).resolve().parents[2]


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def problems(engine, superstage):
    binaries = engine / "Engine/Binaries/Win64"
    for name in ("UnrealEditor.exe", "UnrealEditor-Cmd.exe"):
        if not (binaries / name).is_file():
            yield f"Missing {binaries / name}"
    build = read(binaries / "UnrealEditor.modules")["BuildId"]
    base_dir = MIRROR if superstage else ROOT
    version = read(engine / "Engine/Build/Build.version")
    expected = "5.8" if superstage else "5.9"
    if f"{version['MajorVersion']}.{version['MinorVersion']}" != expected:
        yield f"This launcher requires UE {expected}."
    project = read(base_dir / "LiveEventTest.uproject")
    if project["EngineAssociation"] != expected:
        yield f"Project is associated with a different engine than UE {expected}."
    targets = [(base_dir, project)]
    # The editor target enables TSAVPrevisTools via the target rules rather
    # than the .uproject. Inspect its module as well as the descriptor plugins.
    for name in PLUGINS:
        folder = base_dir / "Plugins" / name
        targets.append((folder, read(folder / f"{name}.uplugin")))
    if superstage:
        if MIRROR.resolve() != MIRROR or project != mirrored_project():
            yield "Staged project does not match the native project."
        recorded = read(MIRROR / "editor-inputs.json")
        inputs = {rel.as_posix(): digest(ROOT / rel) for rel in sources()}
        staged = {rel.as_posix(): digest(MIRROR / rel) for rel in sources(MIRROR)}
        if inputs != recorded or staged != inputs:
            yield "SuperStage sources changed. Refresh the isolated build with -Build."
        vendor = {rel: digest(ROOT / rel) for rel in vendor_files(ROOT)}
        if vendor != {rel: digest(MIRROR / rel) for rel in vendor_files(MIRROR)}:
            yield "SuperStage vendor binaries changed. Refresh the isolated build with -Build."
        # Check the vendor release and resources as well as the project DLLs.
        if subprocess.call(["powershell.exe", "-NoProfile", "-NonInteractive",
                            "-ExecutionPolicy", "Bypass", "-File", ROOT / "Build/Test-SuperStage.ps1",
                            "-UnrealRoot", engine, "-Staged", "-AsObject"], cwd=ROOT,
                           stdout=subprocess.DEVNULL):
            yield "Vendor plugin preflight failed"
    for base, descriptor in targets:
        binary = base / "Binaries/Win64"
        file = binary / "UnrealEditor.modules"
        if not file.is_file():
            yield f"Missing {file}"
            continue
        manifest = read(file)
        if manifest["BuildId"] != build:
            yield f"{file.relative_to(ROOT)} targets {manifest['BuildId']}, engine is {build}"
        for entry in descriptor["Modules"]:
            module = entry["Name"]
            dll = binary / manifest["Modules"].get(module, "")
            if not dll.is_file():
                yield f"Missing {module} binary"
                continue
            # Timestamps are a freshness warning, not proof of byte identity.
            source_dir = base / "Source" / module
            if not source_dir.is_dir():
                yield f"Missing source directory for {module}"
            changed = [p for p in source_dir.rglob("*")
                       if p.suffix in {".cpp", ".h", ".inl", ".cs"}
                       and p.stat().st_mtime_ns > dll.stat().st_mtime_ns]
            if base == base_dir:
                changed.extend(p for p in (base / "Source").glob("*.Target.cs")
                               if p.stat().st_mtime_ns > dll.stat().st_mtime_ns)
            if changed:
                yield f"{module}: {len(changed)} sources newer than the editor DLL (e.g. {changed[0].name})"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", type=Path, required=True)
    parser.add_argument("--superstage", action="store_true")
    args = parser.parse_args()
    try:
        issues = list(problems(args.engine.resolve(), args.superstage))
    except (OSError, KeyError, ValueError) as exc:
        issues = [str(exc)]
    for message in issues:
        print(f"BLOCKED: {message}")
    if issues:
        raise SystemExit(2)
    print("Editor binary compatibility checks passed. No editor tests were launched.")
