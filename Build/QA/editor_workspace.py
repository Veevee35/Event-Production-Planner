"""Stage UE 5.8 editor inputs into an ignored project with independent binaries."""
import hashlib
import json
from pathlib import Path
import shutil
import sys


ROOT = Path(__file__).resolve().parents[2]
MIRROR = ROOT / "Saved/SuperStage58"
PLUGINS = ("TSAVLEDTools", "TSAVPrevisRuntime", "TSAVPrevisTools")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def sources(base=ROOT):
    for folder in (base / "Source", *(base / "Plugins" / name / "Source" for name in PLUGINS)):
        for path in folder.rglob("*"):
            if path.is_file():
                yield path.relative_to(base)
    for name in PLUGINS:
        yield Path("Plugins") / name / f"{name}.uplugin"


def vendor_files(base):
    plugin = base / "Plugins/SuperStage"
    yield Path("Plugins/SuperStage/SuperStage.uplugin")
    for file in (plugin / "Binaries/Win64").glob("*"):
        if file.suffix.lower() in {".dll", ".modules"}:
            yield file.relative_to(base)


def project():
    data = json.loads((ROOT / "LiveEventTest.uproject").read_text(encoding="utf-8-sig"))
    data["EngineAssociation"] = "5.8"
    return data


def prepare():
    # Never link vendor or project data back into the primary editor tree.
    if MIRROR.resolve() != MIRROR:
        raise ValueError("Expected a local directory for the SuperStage workspace")
    receipt = MIRROR / "editor-inputs.json"
    if MIRROR.exists() and not receipt.exists():
        raise ValueError(f"Unmanaged workspace at {MIRROR}. Preserve it before building.")
    MIRROR.mkdir(parents=True, exist_ok=True)
    if not receipt.exists():
        receipt.write_text("{}", encoding="utf-8")
    previous = json.loads(receipt.read_text(encoding="utf-8"))
    current = {}
    for rel in sources():
        source, target = ROOT / rel, MIRROR / rel
        if not target.resolve().is_relative_to(MIRROR):
            raise ValueError(f"Unexpected workspace link: {rel}")
        expected = digest(source)
        if target.exists() and digest(target) != expected and digest(target) != previous.get(rel.as_posix()):
            raise ValueError(f"Preserve local mirror edits before updating {rel}")
        current[rel.as_posix()] = expected
    removed = (set(previous) | {rel.as_posix() for rel in sources(MIRROR)}) - set(current)
    if removed:
        raise ValueError(f"Obsolete editor sources: {sorted(removed)}. Retain the old workspace and prepare a clean one.")
    for name, expected in current.items():
        target = MIRROR / name
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.exists() or digest(target) != expected:
            shutil.copy2(ROOT / name, target)
    receipt.write_text(json.dumps(current, sort_keys=True, indent=2), encoding="utf-8")
    descriptor = MIRROR / "LiveEventTest.uproject"
    text = json.dumps(project(), indent=2)
    if not descriptor.exists() or descriptor.read_text(encoding="utf-8") != text:
        descriptor.write_text(text, encoding="utf-8")
    # Do not pick up SketchUp, customer rooms, Saved or developer collections.
    # The vendor plugin has precompiled modules, no UBT source or build rules.
    folders = ["Config", "Content/DMX", "Content/TSAV/App", "Content/TSAV/Fixtures",
               "Content/TSAV/Materials", "Build/ShowFixtures", "Build/ShowPlanner",
               "Plugins/SuperStage", "Plugins/TSAVLEDTools/Content", "Plugins/TSAVPrevisTools/Resources"]
    for folder in folders:
        origin = ROOT / folder
        if not origin.is_dir():
            raise FileNotFoundError(origin)
        for source in origin.rglob("*"):
            if not source.is_file():
                continue
            rel = source.relative_to(ROOT)
            target = MIRROR / rel
            if any(part in ("Saved", "Intermediate") for part in rel.parts):
                continue
            if not target.resolve().is_relative_to(MIRROR):
                raise ValueError(f"Unexpected workspace link: {rel}")
            if target.exists() and target.stat().st_size == source.stat().st_size and target.stat().st_mtime_ns == source.stat().st_mtime_ns:
                if source.suffix.lower() not in {".dll", ".modules", ".uplugin"} or digest(target) == digest(source):
                    continue
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
        print(f"Staged {folder}", flush=True)
    print(f"Isolated SuperStage project: {descriptor}")


if __name__ == "__main__":
    try:
        prepare()
    except (OSError, ValueError) as exc:
        sys.exit(str(exc))
