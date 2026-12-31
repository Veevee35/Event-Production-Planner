"""Exercise real .tsav validation in a disposable Windows Development package.

The existing ArtSession QA opens the practice show through LoadInternal twice
and runs a private Art-Net loopback. An explicit refusal to open is the only
acceptable result for a damaged example. A crash or generic timeout cannot pass.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

from native import DEFAULT, ROOT, check


def examples(original):
    # The positive control uses the exact same JSON writer as the damaged files.
    yield "Valid", original, None
    yield "Legacy", {k: v for k, v in original.items()
                     if k not in {"showPlan", "eventSetup", "settings", "timeline"}}, None
    yield "FutureVersion", dict(original, formatVersion=999), "formatVersion"
    yield "DuplicateObject", dict(original, objects=original["objects"] + [original["objects"][0]]), "objects.id"
    yield "InvalidTimeline", dict(original, timeline=[]), "timeline"
    yield "TruncatedPlan", dict(original, showPlan='{"state":'), "showPlan"
    yield "WrongPlanType", dict(original, showPlan=1234), "showPlan"
    yield "WrongStateType", dict(original, showPlan='{"state":[]}'), "showPlan"
    yield "TruncatedEventSetup", dict(original, eventSetup='{"options":'), "eventSetup"
    yield "FutureRecipe", dict(original, eventSetup='{"version":999,"options":{}}'), "eventSetup"
    yield "WrongSettingsType", dict(original, settings=[]), "settings"
    yield "WrongHouseType", dict(original, settings={"houseLights": "off"}), "settings.houseLights"


def run(archive):
    source = archive.resolve() / "Windows"
    relative_exe = Path("LiveEventTest/Binaries/Win64/LiveEventTest.exe")
    check((source / relative_exe).is_file(), "Missing Development build")
    scratch = ROOT / "Saved/QA"
    scratch.mkdir(parents=True, exist_ok=True)
    check(not scratch.resolve().is_relative_to(source), "archive contains scratch directory")
    output = Path(tempfile.mkdtemp(prefix="recovery-", dir=scratch))
    print(f"Recovery evidence: {output}", flush=True)
    failures = []
    with tempfile.TemporaryDirectory(prefix="pkg-", dir=scratch) as temp:
        package = Path(temp) / "Windows"
        shutil.copytree(source, package, ignore=shutil.ignore_patterns("Saved", "TSAV Projects"))
        exe = package / relative_exe
        example = package / "Guide/Scene-Stack-Practice.tsav"
        original = json.loads(example.read_text(encoding="utf-8-sig"))
        for name, document, field in examples(original):
            case = output / name
            case.mkdir()
            log = case / "Runtime.log"
            example.write_text(json.dumps(document, ensure_ascii=False, allow_nan=False), encoding="utf-8")
            command = [exe, "-Unattended", "-NoSound", "-NoSplash", "-NullRHI", "-TSAVArtSessionQA",
                       f"-abslog={log}", f"-UserDir={case}"]
            process = subprocess.run(command, cwd=exe.parent, timeout=120, creationflags=subprocess.CREATE_NO_WINDOW)
            data = log.read_text(encoding="utf-8-sig", errors="replace")
            check(process.returncode == 0 and "Log file closed" in data, f"{name}: abnormal shutdown")
            accepted = "TSAV_ART_SESSION_PASS" in data
            rejected = "TSAV_ARTNET_FAIL Open shipped practice show" in data
            check(accepted != rejected, f"{name}: inconclusive native result, see {log}")
            if field is None:
                check(accepted, f"{name} practice show failed the positive control")
                print(f"PASS {name} show reopened and produced loopback frames.", flush=True)
            elif accepted:
                failures.append(name)
                print(f"FAIL {name}: corrupt show accepted and played.", flush=True)
            elif not any("TSAV_PROJECT_REJECT " in line and f"({field})" in line for line in data.splitlines()):
                failures.append(name)
                print(f"FAIL {name}: missing rejection detail for {field}.", flush=True)
            else:
                print(f"PASS {name}: rejected on open.", flush=True)
    if failures:
        raise SystemExit("Failed recovery checks: " + ", ".join(failures))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, default=DEFAULT)
    run(parser.parse_args().archive)
