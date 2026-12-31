"""Run one JS integration script against a new unattended Unreal test room."""
import argparse
import mmap
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time

from run import BRIDGE_TESTS, PLANNER, ROOT


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("windows", type=Path)
    parser.add_argument("script", choices=BRIDGE_TESTS)
    args = parser.parse_args()
    exe = args.windows.resolve() / "LiveEventTest/Binaries/Win64/LiveEventTest.exe"
    if os.name != "nt" or not exe.is_file():
        parser.error("Supply a packaged Windows Development folder.")
    with exe.open("rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as data:
        if data.find("TSAVPlannerBridge".encode("utf-16le")) < 0:
            parser.error("Missing Development automation. Nothing launched.")
    with tempfile.TemporaryDirectory(prefix="PlannerBridge-") as tmp:
        work = Path(tmp)
        user, local, roaming = work/"User", work/"Local", work/"Roaming"
        for folder in (user, local, roaming):
            folder.mkdir()
        log = work / "Runtime.log"
        env = dict(os.environ, LOCALAPPDATA=str(local), APPDATA=str(roaming),
                   TEMP=tmp, TMP=tmp, STUDIO65=tmp)
        saved = user / "Saved"
        state = saved / "PlannerLocal.txt"
        render = args.script == "studio65-browser.cjs"
        command = [str(exe), "-Unattended", "-NoSplash", "-NoSound", "-NoCrashDialog",
                   "-TSAVPlannerQA", "-TSAVPlannerBridge", "-abslog="+str(log), "-UserDir="+str(user)]
        command += (["-RenderOffscreen", "-windowed", "-ResX=1280", "-ResY=720",
                     "-nopsoPrecache", "-NoShaderPipelineCache", "-ini:Engine:[SystemSettings]:r.PSOPrecaching=0"]
                    if render else ["-NullRHI"])
        app = subprocess.Popen(command, cwd=exe.parent, env=env, creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            deadline = time.monotonic() + 75
            while not (state.exists() and state.stat().st_size > 60):
                if app.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError(f"Development bridge failed to start, exit={app.poll()}")
                time.sleep(.15)
            # Never accept an existing user's session or pass a token on the command line.
            if not re.fullmatch(r"http://127\.0\.0\.1:\d+/#\S+", state.read_text().strip()):
                raise RuntimeError("Unexpected bridge address")
            subprocess.run(["node", str(PLANNER / args.script), str(saved)], cwd=ROOT,
                           env=dict(os.environ, STUDIO65=tmp), check=True, timeout=115)
        finally:
            if app.poll() is None:
                saved.mkdir(parents=True, exist_ok=True)
                (saved / "StopPlanner.txt").touch()
                try:
                    app.wait(timeout=35)
                except subprocess.TimeoutExpired:
                    app.kill()
                    app.wait()
                    raise
        data = log.read_text(encoding="utf8", errors="replace")
        if app.returncode or "TSAV_PLANNER_PASS" not in data or re.search(
                r"Fatal error|Assertion failed|ensure condition failed|TSAV_\w+_FAIL\b", data, re.I):
            raise RuntimeError(f"Native run failed, exit={app.returncode}")
        if args.script in {"live.test.cjs", "led-live.test.cjs"} and "TSAV_PLANNER_ROUNDTRIP_PASS" not in data:
            raise RuntimeError("Missing native save and reload confirmation")
        print("Native round trip:", "TSAV_PLANNER_ROUNDTRIP_PASS" in data)


if __name__ == "__main__":
    main()
