"""Run the Planner audit from any directory. No installations, publishes or production hosts."""
import argparse
import datetime as dt
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
QA = ROOT / "Build/QA"
PLANNER = ROOT / "Build/ShowPlannerTests"
SERVER = ROOT / "Build/ShowServer"
VERSION = (ROOT / "Build/Installer/version.txt").read_text().strip()
PY = [sys.executable, "-B"]
GROUPS = "planner server standby docs browser restore field load mobile helpers native recovery bridge installer".split()


def assess(group, name, data, fmt, extra):
    """Treat missing, skipped or incomplete child results as a failed check."""
    counts, issues = {}, []
    if fmt == "tap":
        counts = {k:int(v) for k,v in re.findall(r"^# (tests|pass|fail|cancelled|skipped|todo) (\d+)", data, re.M)}
        issues.extend(re.findall(r"^not ok \d+ - (.+)$", data, re.M))
        if (not counts.get("tests") or counts.get("tests") != counts.get("pass")) and not issues:
            issues.append("Incomplete TAP, skipped or cancelled tests")
    elif fmt == "unittest":
        count = re.search(r"^Ran (\d+) tests? in ", data, re.M)
        counts = {"tests": int(count[1]) if count else 0}
        counts.update({k:int(v) for k,v in re.findall(r"(skipped|errors|failures|expected failures|unexpected successes)=(\d+)",data)})
        issues.extend(re.findall(r"^(?:FAIL|ERROR): (.+)$", data, re.M))
        if (not counts["tests"] or not re.search(r"^OK$", data, re.M)) and not issues:
            issues.append("Incomplete unittest run or skipped tests")
    elif group == "recovery":
        cases = re.findall(r"^(PASS|FAIL) (\w+)", data, re.M)
        counts = {"tests":len(cases), "pass":sum(result=="PASS" for result,_ in cases)}
        issues.extend(label+" accepted" for result,label in cases if result=="FAIL")
    elif group == "native":
        matches = re.findall(r"^Passed (\d+) native scenarios", data, re.M)
        if matches:
            counts = {"tests":int(matches[-1])}
        issues.extend(re.findall(r"^FAIL (.+)$", data, re.M))
    elif group == "load":
        try:
            values = json.loads(data)
            if (str(values["users"]) != extra["PLANNER_USERS"] or values["matrix"] != extra["PLANNER_MATRIX"]
                    or str(values["revisions"]) != extra["PLANNER_ROUNDS"]
                    or values["tls"] != ("PLANNER_TEST_CERT" in extra)):
                issues.append("Load scenario mismatch")
            counts = {k:values[k] for k in ("users","revisions","reports","messages","voiceFrames")}
            for stream in ("audio","chat","api"):
                if values[stream]["count"] <= 0:
                    issues.append(f"Missing {stream} measurements")
                counts[stream+"Deliveries"] = values[stream]["count"]
                counts[stream+"P95ms"] = values[stream]["p95ms"]
        except (KeyError, TypeError, ValueError):
            issues.append("Missing or incomplete load report")
    elif group == "editor":
        issues.extend(re.findall(r"^BLOCKED: (.+)$", data, re.M))
    elif group == "helpers" and name == "installed-models":
        issues.extend(re.findall(r"^No .+ installed$", data, re.M))
    # Deliberate lower bounds, reviewed when test cases are retired or consolidated.
    minimum = {"planner":420, "server":140, "restore":12, "recovery":12, "native":17}.get(group)
    if minimum and counts.get("tests", 0) < minimum:
        issues.append(f"Expected at least {minimum} cases")
    return counts, issues


def run_process(command, output, env, timeout):
    windows = os.name == "nt"
    with output.open("wb") as log:
        proc = subprocess.Popen(command, cwd=ROOT, env=env, stdin=subprocess.DEVNULL,
                                stdout=log, stderr=subprocess.STDOUT, start_new_session=not windows,
                                creationflags=subprocess.CREATE_NO_WINDOW if windows else 0)
        try:
            return proc.wait(timeout=timeout)
        except (subprocess.TimeoutExpired, KeyboardInterrupt):
            if windows:
                subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                               capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
            else:
                os.killpg(proc.pid, signal.SIGKILL)
            proc.wait(timeout=15)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("groups", nargs="*", help="default Windows audit, or any of " + ", ".join(GROUPS + ["editor"]))
    parser.add_argument("--release-root", type=Path, default=os.getenv("EPP_RELEASE_ROOT"))
    parser.add_argument("--evidence", type=Path, help="parent directory for unique, private QA reports")
    parser.add_argument("--previous", type=Path, default=os.getenv("EPP_PREVIOUS_MSI"))
    parser.add_argument("--archive", type=Path, default=ROOT / "Saved/Packages/TSAV59Live")
    parser.add_argument("--mobile-lib", type=Path, default=os.getenv("EPP_MOBILE_LIB", ROOT / "AndroidCrew/out/lib"))
    parser.add_argument("--render", action="store_true", help="add full GPU suite to native")
    parser.add_argument("--publish-samples", action="store_true", help="refresh validated practice shows and gallery for release")
    parser.add_argument("--engine", type=Path, help="Unreal 5.9 directory for editor preflight")
    parser.add_argument("--superstage", type=Path, help="Unreal 5.8 directory for SuperStage preflight")
    parser.add_argument("--tls", action="store_true", help="use ephemeral loopback TLS for load scenarios")
    parser.add_argument("--installed-models", action="store_true", help="also exercise installed Blender and SketchUp formats")
    parser.add_argument("--rounds", type=int, default=24, help="load test half-second rounds per scenario")
    args = parser.parse_args()
    if not set(args.groups) <= set(GROUPS + ["editor"]) or not 6 <= args.rounds <= 600:
        parser.error("Unknown group or invalid rounds (6–600)")
    selected = args.groups or GROUPS
    if args.publish_samples and not (args.render and "native" in selected):
        parser.error("--publish-samples requires native --render")
    base = args.evidence.resolve() if args.evidence else ROOT / "Saved/QA"
    base.mkdir(parents=True, exist_ok=True)
    dest = Path(tempfile.mkdtemp(prefix=dt.datetime.now().strftime("%Y%m%d-%H%M%S-"), dir=base))
    print("Results", dest, flush=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PLANNER_", "TSAV_", "EPP_"))}
    for key in ("PYTHONOPTIMIZE", "RADIO_SCREENSHOT", "RADIO_DESKTOP_SCREENSHOT", "RADIO_MANAGE_SCREENSHOT",
                "BELTPACK_SCREENSHOT", "INTERCOM_IMAGES", "RADIO_CONSOLE_IMAGES", "COMMS65_IMAGES",
                "PURCHASING_IMAGE", "STUDIO65"):
        env.pop(key, None)
    env.update(PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1", PYTHON=sys.executable, NO_COLOR="1",
               EPP_QA_OUTPUT=str(dest), PATH=str(Path(sys.executable).parent) + os.pathsep + env["PATH"])
    env["NODE_PATH"] = os.pathsep.join(filter(None, [str(QA / "node_modules"), env.get("NODE_PATH")]))
    archive = args.archive.resolve()
    windows = archive / "Windows"
    release = args.release_root.resolve() if args.release_root else None
    payload = release / "Stage" / VERSION / "Payload" if release else windows
    results = []

    def record(group, name, status, elapsed=0, reason="", counts=None):
        results.append(dict(group=group, name=name, status=status, seconds=round(elapsed, 2),
                            detail=reason, counts=counts or {}))
        print(f"{status:8} {group}/{name} {elapsed:.1f}s {reason}", flush=True)
        (dest / "results.json").write_text(json.dumps(dict(version=VERSION, groups=selected,
            render=args.render, rounds=args.rounds, tls=args.tls, results=results), indent=2), encoding="utf8")

    def run(group, name, command, timeout=135, *, needs=(), extra=None, format=None):
        missing = [str(p) for p in needs if not p or not p.exists()]
        if missing:
            record(group, name, "BLOCKED", reason="Missing " + ", ".join(missing))
            return False
        started = time.monotonic()
        log = dest / f"{group}-{name}.log"
        try:
            code = run_process([str(arg) for arg in command], log, {**env, **(extra or {})}, timeout)
        except (subprocess.TimeoutExpired, OSError) as e:
            record(group, name, "TIMEOUT" if isinstance(e, subprocess.TimeoutExpired) else "BLOCKED",
                   time.monotonic() - started, str(e))
            return False
        data = log.read_text(encoding="utf8", errors="replace")
        counts, issues = assess(group, name, data, format, extra)
        if group == "native" and args.render and counts.get("tests", 0) < 63:
            issues.append("Expected at least 63 rendered package scenarios")
        note = " | ".join(issues)
        status = "FAIL" if code or note else "PASS"
        if code == 2 and group == "editor":
            status = "BLOCKED"
        record(group, name, status, time.monotonic() - started,
               note or (f"exit {code}" if code else ""), counts)
        return status == "PASS"

    if "browser" in selected:
        for folder, pattern, minimum in [(PLANNER,"*.cjs",19),(SERVER,"test_*.cjs",14),(PLANNER,"*.html",6)]:
            if len(list(folder.glob(pattern))) < minimum:
                record("browser", folder.name+pattern, "FAIL", reason=f"Expected at least {minimum} scripts")
    if "planner" in selected:
        run("planner", "tests", ["node", "--test", "--test-reporter=tap", "--experimental-test-coverage",
            "--test-coverage-include=Build/ShowPlanner/*.js",
            *sorted(PLANNER.glob("*.test.js"))], format="tap")
    if "server" in selected:
        run("server", "tests", PY + ["-m", "unittest", "discover", "-v", "-s", SERVER], 360, format="unittest")
    if "standby" in selected:
        run("standby", "responses", PY + [QA/"standby.py"])
    if "docs" in selected or "browser" in selected:
        built = run("docs", "tutorial", ["node", "Docs/Tutorial/build.mjs"])
        if built:
            run("docs", "downloads", ["node", "Docs/Tutorial/test-downloads.mjs"])
            run("docs", "pre-show", ["node", "Docs/Tutorial/test-checks.cjs"])
        else:
            record("docs", "downloads", "BLOCKED", reason="Tutorial build failed")
            record("docs", "pre-show", "BLOCKED", reason="Tutorial build failed")
    if "browser" in selected:
        for path in sorted(PLANNER.glob("*.cjs")):
            if path.name == "tutorial66-browser.cjs" and not built:
                record("browser", path.stem, "BLOCKED", reason="Tutorial build failed")
            elif path.name not in BRIDGE_TESTS:
                run("browser", path.stem, ["node", path])
        for path in sorted(SERVER.glob("test_*.cjs")):
            if path.name not in {"test_load.cjs", "test_scale.cjs"}:
                companion = {"PLANNER_COMPANION_MODULE":str(SERVER/"companion64")} if path.name=="test_hardware64.cjs" else {}
                run("browser", path.stem, ["node", path], 210, extra=companion)
        for script in ("fixtures", "navigation", "persistence", "planner-persistence"):
            run("browser", script, ["node", QA / (script + ".cjs")], 240)
    if "field" in selected:
        run("field", "failover", PY + [QA/"failover.py"], 180)
        for script in ("shared-recovery", "signal-bench"):
            run("field", script, ["node", QA / (script + ".cjs")], 90)
    if "restore" in selected:
        run("restore", "backups", ["node", "--test", "--test-reporter=tap", QA/"backups.cjs"], format="tap")
    if "load" in selected:
        # Continue through all stages even after frame loss in an earlier one.
        with tempfile.TemporaryDirectory(prefix="Planner-load-") as tmp:
            try:
                if args.tls:
                    from loopback import certificate
                    tls = certificate(Path(tmp))
                else:
                    tls = {}
            except (ImportError, OSError, ValueError) as e:
                record("load", "tls", "BLOCKED", reason=str(e))
            else:
                for count, mode in [(15,"all"), (15,"split"), (15,"whisper"), (25,"departments"), (50,"departments")]:
                    extra = dict(tls, PLANNER_ROUNDS=str(args.rounds), PLANNER_MATRIX=mode, PLANNER_USERS=str(count))
                    run("load", f"{count}-{mode}", ["node", SERVER / "test_load.cjs"], 120+args.rounds, extra=extra)
    if "mobile" in selected:
        android = ROOT / "AndroidCrew"
        jar = Path(env.get("ANDROID_HOME", r"C:\Program Files (x86)\Android\android-sdk")) / "platforms/android-36/android.jar"
        out = dest / "mixer"
        out.mkdir()
        lib = args.mobile_lib.resolve()
        run("mobile", "install-guard", PY + ["-m", "unittest", "discover", "-s", android/"tests", "-v"], format="unittest")
        run("mobile", "protocol", PY + [android/"tests/protocol/run.py", "--lib", lib],
            needs=[lib/n for n in ("okhttp-3.14.9.jar", "okio-1.17.2.jar", "json-20250517.jar")])
        if run("mobile", "compile", ["javac", "--release", "8", "-encoding", "UTF-8", "-cp", jar, "-d", out,
            android/"src/com/tenthson/crew/CrewAudio.java", android/"tests/MixerTest.java"], needs=[jar]):
            run("mobile", "mixer", ["java", "-ea", "-cp", out, "com.tenthson.crew.MixerTest"])
        else:
            record("mobile", "mixer", "BLOCKED", reason="Compile failed")
        run("mobile", "phone", ["node", android/"tests/ui.cjs"])
        run("mobile", "video", PY + [android/"Video/test_video.py","-v"], format="unittest")
        run("mobile", "monitor", ["node", android/"Video/test-monitor.cjs"])
    if "helpers" in selected:
        for label in ("Mail", "Package"):
            tool = payload / "ShowPlanner" / f"Planner{label}.exe"
            run("helpers", label.lower(), PY + [f"Build/Show{label}/test_{label.lower()}.py", tool],
                needs=[tool], format="unittest" if label=="Mail" else None)
        converter = payload / "TSAVModelTools/TSAVSketchUp.exe"
        run("helpers", "models", PY + ["Build/TSAVModelTools/TestModels.py", converter], 360, needs=[converter])
        if args.installed_models:
            run("helpers", "installed-models", PY + ["Build/TSAVModelTools/TestModels.py"], 650,
                needs=[ROOT/"Build/TSAVModelTools/TSAVSketchUp.exe"])
    if "native" in selected:
        run("native", "package", PY + [QA/"native.py", "--archive", archive] + (["--render"] if args.render else [])
            + (["--publish-samples"] if args.publish_samples else []),
            2700, needs=[windows, QA/"native.py"])
    if "recovery" in selected:
        run("recovery", "corrupt-shows", PY + [QA/"native_recovery.py", "--archive", archive],
            1100, needs=[windows, QA/"native_recovery.py"])
    if "editor" in selected:
        for name, folder in (("editor", args.engine), ("superstage", args.superstage)):
            if not folder:
                record("editor", name, "BLOCKED", reason="Supply the engine directory")
                continue
            run("editor", name, PY + [QA/"native_editor.py", "--engine", folder.resolve()] +
                (["--superstage"] if name == "superstage" else []), needs=[folder])
    if "bridge" in selected:
        for script in BRIDGE_TESTS:
            run("bridge", script[:-4], PY + [QA/"bridge.py", windows, script], 240, needs=[windows, QA/"bridge.py"])
        with tempfile.TemporaryDirectory(prefix="Planner-crew-") as tmp:
            run("bridge", "crew", PY + [PLANNER/"host69.py", windows, "--qr"], 240, needs=[windows],
                extra={"TEMP":tmp, "TMP":tmp})
    if "installer" in selected:
        if not release or not args.previous:
            record("installer", "upgrade", "BLOCKED", reason="Specify --release-root and --previous")
        else:
            run("installer", "upgrade", PY + [QA/"native_installer.py", "--release-root", release,
                "--previous", args.previous.resolve()], 500, needs=[release, args.previous, QA/"native_installer.py"])
            current = release / "Release" / VERSION / f"Event-Production-Planner-{VERSION}-Win64.msi"
            run("installer", "pair", PY + [QA/"disposable_upgrade.py", args.previous.resolve(), current],
                needs=[args.previous, current, QA/"disposable_upgrade.py"])
    failed = [row for row in results if row["status"] != "PASS"]
    suite = ET.Element("testsuite", name="Planner", tests=str(len(results)), failures=str(len(failed)))
    for row in results:
        case = ET.SubElement(suite, "testcase", classname=row["group"], name=row["name"], time=str(row["seconds"]))
        if row["status"] != "PASS":
            ET.SubElement(case, "failure", type=row["status"], message=row["detail"]).text = (
                f"See {row['group']}-{row['name']}.log if the check started.")
    ET.ElementTree(suite).write(dest / "junit.xml", encoding="utf-8", xml_declaration=True)
    print(f"{len(results)-len(failed)}/{len(results)} checks passed. {dest}")
    return int(bool(failed) or not results)


BRIDGE_TESTS = ("live.test.cjs", "alternatives-live.test.cjs", "collab-live.test.cjs",
                "coverage-live.test.cjs", "led-live.test.cjs", "studio-live.cjs", "studio65-browser.cjs")

if __name__ == "__main__":
    sys.exit(main())
