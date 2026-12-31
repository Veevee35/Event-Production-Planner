"""Run Windows Development package tests on a disposable copy.

python -B Build/QA/native.py [--archive Saved/Packages/TSAV59Live] [--render]
Use --render on a GPU workstation. Headless mode expects an existing fixture
gallery in the archive. Both modes need a packaged Development build, PowerShell,
Node and ~2 GB scratch space. Use a build archive, never an installed workspace.
The release-only --publish-samples option refreshes the development gallery
and generated examples after every suite passes.
"""
import argparse
from collections import Counter
import csv
from datetime import datetime
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
DEFAULT = ROOT / "Saved/Packages/TSAV59Live"
# Minimum scenario counts (headless, GPU). Catch deleted PowerShell invocations
# as well as individual failures. Additional scenarios are picked up automatically.
SUITES = {"Phase2": (1, 1), "Production": (13, 31), "Events": (2, 29), "Fixtures": (1, 2)}


def check(test, message):
    if not test:
        raise ValueError(message)


def inspect_schedule(saved):
    """Check the actual exported bytes as well as the browser's pass markers."""
    projects = saved / "ScheduleQA"
    restored = list(projects.glob("Production check - restored *.tsav"))
    check(len(restored) == 1 and restored[0].read_bytes() == (projects / "Production check.tsav").read_bytes(),
          "restored copy does not match the original synthetic room")
    exports = saved / "TSAV Projects/Exports"
    # Check both the early issue and the populated packet sent after scheduling.
    guide = (exports / "Field-guide.html").read_text(encoding="utf-8-sig")
    packet = re.search(r"<script type=application/json id=packet>(.*?)</script>", guide, re.S)
    check(packet, "offline guide has no embedded packet")
    data = json.loads(packet[1])
    check(data["id"] and data["show"] and data["venue"] and
          all(isinstance(data[k], list) for k in ("events", "trips", "cables", "tasks", "units")),
          "invalid field packet")
    index = json.loads((exports / "Field-index.json").read_text(encoding="utf-8-sig"))
    populated = [p for p in exports.glob("Field-guide*.html") if p.name != "Field-guide.html"]
    check(len(populated) == 1, "expected a second field guide")
    packet = re.search(r"<script type=application/json id=packet>(.*?)</script>",
                       populated[0].read_text(encoding="utf-8-sig"), re.S)
    check(packet, "second guide has no packet")
    late = json.loads(packet[1])
    check(late["id"] == data["id"] == index["id"] and late["show"] == data["show"]
          and late["venue"] == data["venue"], "field guide changed booking")
    for key in ("events", "trips", "cables", "tasks", "units"):
        actual = [item["id"] for item in late[key]]
        check(actual and all(actual) and len(set(actual)) == len(actual)
              and sorted(actual) == sorted(index[key]), f"offline {key} differ from saved booking")
    check(len(late["events"]) == 13 and len(late["trips"]) == 2, "missing field schedule")
    raw = (exports / "Event-schedule.ics").read_bytes()
    check(raw.startswith(b"BEGIN:VCALENDAR\r\n") and raw.endswith(b"END:VCALENDAR\r\n"),
          "truncated calendar")
    check(all(len(line) <= 75 and b"\n" not in line and b"\r" not in line
              for line in raw.split(b"\r\n")), "calendar folding or CRLF error")
    text = raw.replace(b"\r\n ", b"").decode("utf-8")
    events = re.findall(r"BEGIN:VEVENT\r\n(.*?)END:VEVENT\r\n", text, re.S)
    check(len(events) == 13, "expected all 13 synthetic schedule events")
    ids = set()
    for event in events:
        fields = dict(line.split(":", 1) for line in event.splitlines())
        uid = fields["UID"]
        check(uid.startswith(data["id"] + "-") and uid not in ids, "foreign or duplicate event ID")
        ids.add(uid)
        check(fields["SUMMARY"].startswith(data["show"]) and fields["LOCATION"] == data["venue"],
              "wrong calendar show or venue")
        start = datetime.strptime(fields["DTSTART"], "%Y%m%dT%H%M%SZ")
        if "DTEND" in fields:
            check(datetime.strptime(fields["DTEND"], "%Y%m%dT%H%M%SZ") > start, "non-positive duration")
    check(ids == {f"{late['id']}-{e['id']}@event-production-planner" for e in late["events"]},
          "offline events and calendar UIDs disagree")
    print(f"Verified {len(ids)} calendar entries, both offline packets and restored room.")


def gallery(windows, audited):
    """Cross-check the generated fixture gallery against its part and patch data."""
    folder = windows / "FixtureReview"

    def rows(path):
        with path.open(encoding="utf-8-sig", newline="") as f:
            return list(csv.DictReader(f))

    fixtures = rows(folder / "Fixtures.csv")
    parts = rows(folder / "Parts.csv")
    live = rows(audited / "Fixtures.csv")
    check(fixtures, "empty fixture gallery")
    check(len(fixtures) == len(live), "stale gallery size")
    # NullRHI sets page coordinates to zero. Every data column must still
    # match the new live audit for each fixture, including preview-only reasons.
    for published, current in zip(fixtures, live):
        check(all(published[k] == current[k] for k in published if k not in ("Sheet", "Row", "Column")),
              f"stale gallery entry for {published['Definition']}")
    check(len({r["Definition"] for r in fixtures}) == len(fixtures), "duplicate fixture IDs")
    pages = {f"Fixtures-{n:02}.png" for n in range(1, (len(fixtures) + 63) // 64 + 1)}
    check(pages == {p.name for p in folder.glob("Fixtures-*.png")}, "missing or stale sheets")
    for name in pages:
        with (folder / name).open("rb") as image:
            check(image.read(8) == b"\x89PNG\r\n\x1a\n", f"invalid PNG {name}")
            image.seek(-12, 2)
            check(image.read(8) == b"\x00\x00\x00\x00IEND", f"truncated PNG {name}")
    counts = Counter((p["Index"], p["Definition"]) for p in parts)
    mismatches = 0
    for n, row in enumerate(fixtures):
        key = row["Index"], row["Definition"]
        location = tuple(int(row[k]) for k in ("Index", "Sheet", "Row", "Column"))
        check(location == (n + 1, n // 64 + 1, n % 64 // 8 + 1, n % 8 + 1),
              f"incorrect gallery location for {key}")
        check(not row["Errors"] and counts.pop(key, 0) == int(row["VisibleParts"]),
              f"fixture or part mismatch for {key}")
        start, span = int(row["Address"]), int(row["Channels"])
        check(start >= 1 and span >= 1 and start + span <= 513, f"patch overflow for {key}")
        patch = tuple(int(row[k]) for k in ("PatchUniverse", "PatchStart", "PatchEnd", "PatchChannels"))
        check(patch == (int(row["Universe"]), start, start + span - 1, span),
              f"catalog and active patch differ for {key}")
        mode = int(row["ModeChannels"])
        reason = row["OutputIssue"]
        check(bool(reason) == ("Preview only -" in row["Review"]),
              f"preview-only status and reason disagree for {key}")
        if "Art-Net encode passed" in row["Review"]:
            check(not reason and mode == span and row["InvalidSource"] == "0",
                  f"unverified fixture marked ready for output: {key}")
        if mode != span and ("Art-Net encode passed" in row["Review"] or reason):
            mismatches += 1
            check("Footprint mismatch" in reason and f"patch {span} ch" in reason and
                  f"active mode {mode} ch" in reason, f"missing footprint details for {key}")
    check(not counts, "orphan fixture parts")
    print(f"Gallery: {len(fixtures)} definitions, {len(parts)} parts, {len(pages)} sheets, "
          f"invalid sources={sum(row['InvalidSource'] == '1' for row in fixtures)}, "
          f"preview-only modes={sum('Preview only' in row['Review'] for row in fixtures)}, "
          f"footprint mismatches={mismatches}.")
    return len(fixtures)


def inspect_logs(logs, suite, render, gallery_size):
    # In addition to the PowerShell success markers, catch late crashes or
    # reported failures even if another validation in the same process passed.
    check(len(logs) > 0, f"{suite} generated no logs")
    for log in logs:
        case = log.parent.name
        data = log.read_text(encoding="utf-8-sig", errors="replace")
        check("-UserDir=" in data and "-Unattended" in data, f"invalid run: {case}")
        for line in data.splitlines():
            if re.search(r"Log\w+: Error:|\b(?:CODEX_)?TSAV_\w+_FAIL(?:ED|URE)?\b|"
                         r"Fatal error:|Assertion failed:|Ensure condition failed:", line):
                raise ValueError(f"{case}: {line[:300]}")
        if case == "CabinetGeometry":
            check("TEST COMPLETE. EXIT CODE: 0" in data, "incomplete LED automation")
        else:
            check("Log file closed" in data, f"unclean shutdown: {case}")
        if case == "Phase2":
            check("TSAV_PROJECT_REJECT_PRESERVED_PASS" in data, "missing active-room recovery check")
        if case == "Fixtures":
            check(f"TSAV_FIXTURE_AUDIT_PASS count={gallery_size} failed=0" in data,
                  "fixture audit and gallery disagree")
        if case == "ArtNet":
            check("TSAV_ARTNET_PASS loopback=1" in data, "missing Art-Net loopback")
        if case == "Schedule":
            inspect_schedule(log.parent / "Saved")
    if render:
        check(any("-RenderOffscreen" in log.read_text(errors="replace")
                  for log in logs) or suite == "Phase2", f"no GPU runs: {suite}")


def run(args):
    source = args.archive.resolve() / "Windows"
    exe = source / "LiveEventTest/Binaries/Win64/LiveEventTest.exe"
    check(exe.is_file(), f"Missing Development package: {exe}")
    scratch = ROOT / "Saved/QA"
    scratch.mkdir(parents=True, exist_ok=True)
    check(not scratch.resolve().is_relative_to(source), "archive contains scratch directory")
    results = Path(tempfile.mkdtemp(prefix="native-", dir=scratch))
    print(f"Native evidence: {results}", flush=True)
    with tempfile.TemporaryDirectory(prefix="pkg-", dir=scratch) as tmp:
        # Test-TSAVPackage.ps1 writes Guide, FixtureReview and GeneratedPractice.
        # Copy both its working tree and runtime, excluding all profile data.
        archive = Path(tmp)
        windows = archive / "Windows"
        shutil.copytree(source, windows, ignore=shutil.ignore_patterns("Saved", "TSAV Projects"))
        for name in ("Build/Test-TSAVPackage.ps1", "Build/ShowPlannerTests/preruns.test.js",
                     "Docs/Start-Here.html", "Docs/Standalone.md"):
            (results / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, results / name)
        shutil.copytree(windows / "ShowPlanner", results / "Build/ShowPlanner")
        failures = []
        passed = 0
        for suite in SUITES:
            command = ["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy",
                       "Bypass", "-File", str(results / "Build/Test-TSAVPackage.ps1"),
                       "-ArchiveDirectory", str(archive), "-Suite", suite]
            if args.render:
                command.append("-Render")
            review = results / "Saved/NativePackageReview"
            before = set(review.glob("Run-*"))
            log = results / f"{suite}.log"
            print(f"Running {suite} ...", flush=True)
            with log.open("wb") as stream:
                code = subprocess.call(command, cwd=results, stdout=stream, stderr=subprocess.STDOUT)
            try:
                check(code == 0, log.read_text(errors="replace")[-900:])
                dirs = set(review.glob("Run-*")) - before
                check(len(dirs) == 1, f"expected one new {suite} review")
                review_dir = dirs.pop()
                logs = list(review_dir.glob("*/Runtime.log"))
                expected = set(re.findall(r"^Passed (\w+)\.", log.read_text(errors="replace"), re.M))
                check({p.parent.name for p in logs} == expected, f"incomplete results for {suite}")
                check(len(logs) >= SUITES[suite][int(args.render)], f"missing scenarios for {suite}")
                count = gallery(windows, review_dir / "Fixtures/Saved/FixtureReview") if suite == "Fixtures" else None
                inspect_logs(logs, suite, args.render, count)
                passed += len(logs)
                print(f"{suite}: {len(logs)} passed", flush=True)
            except (OSError, ValueError, KeyError) as exc:
                failures.append(suite)
                print(f"FAIL {suite}: {exc}", flush=True)
        print(f"Passed {passed} native scenarios in fully successful suites. Evidence: {results}")
        check(not failures, f"Failed suites: {', '.join(failures)}")
        if args.publish_samples:
            check(args.render and source == DEFAULT.resolve() / "Windows",
                  "publish samples only to the local rendered development package")
            for name in ("Scene-Stack-Practice.tsav", "FOH-Cable-Practice.tsav", "FOH-Cable-Practice.csv"):
                generated = results / "Saved/GeneratedPractice" / name
                check(generated.is_file() and generated.stat().st_size, f"missing sample {name}")
                (ROOT / "Saved/GeneratedPractice").mkdir(exist_ok=True)
                shutil.copy2(generated, ROOT / "Saved/GeneratedPractice" / name)
                shutil.copy2(generated, source / "Guide" / name)
            for item in (windows / "FixtureReview").iterdir():
                if re.fullmatch(r"Fixtures-\d+\.png|Fixtures\.(html|csv)|Parts\.csv", item.name):
                    (source / "FixtureReview").mkdir(exist_ok=True)
                    shutil.copy2(item, source / "FixtureReview" / item.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, default=DEFAULT)
    parser.add_argument("--render", action="store_true")
    parser.add_argument("--publish-samples", action="store_true")
    run(parser.parse_args())
