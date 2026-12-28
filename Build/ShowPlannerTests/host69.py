"""Run python host69.py <packaged Development Windows folder> [--qr].

Uses an isolated unattended QA scene, an ephemeral show and loopback only.
--qr also checks the paired technician on the phone listener (opencv-python).
No real planner session, account, external feed or LAN access is needed.
"""
import argparse
import base64
import hashlib
from http.client import HTTPConnection
import json
import mmap
import os
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time
import uuid


def wait(condition, seconds=25):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = condition()
        if value:
            return value
        time.sleep(0.18)
    raise TimeoutError("Waiting for " + condition.__name__)


def port_free():
    try:
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 8793))
            return True
    except OSError:
        return False


def post(origin, path, auth, body):
    assert re.fullmatch(r"http://127\.0\.0\.1:[1-9]\d{0,4}", origin)
    connection = HTTPConnection("127.0.0.1", int(origin.rsplit(":", 1)[1]), timeout=10)
    try:
        headers = {"Content-Type": "application/json", **auth}
        connection.request("POST", path, json.dumps(body).encode(), headers)
        response = connection.getresponse()
        if response.status != 200:
            raise RuntimeError(f"{path} {body.get('op')} returned HTTP {response.status}")
        return json.loads(response.read())
    finally:
        connection.close()


def check(app, local, bridge, decode_qr):
    def ready():
        if app.poll() is not None:
            raise RuntimeError("Planner exited before QA setup")
        return bridge.exists() and bridge.stat().st_size > 60

    wait(ready, 90)
    origin, secret = bridge.read_text("utf-8-sig").strip().split("/#")
    bridge.unlink()
    show = "demo-" + uuid.uuid4().hex
    room = hashlib.md5(show.encode(), usedforsecurity=False).hexdigest() + ".sqlite3"

    def planner(route, op, **fields):
        return post(origin, "/api/crew-" + route, {"Origin": origin, "X-TSAV": secret}, dict(op=op, **fields))

    def host(op="status", **fields):
        return planner("host", op, **fields)

    def start():
        def starting():
            result = host("start", booking=show, bind="127.0.0.1")
            if result["state"] == "error" and result["error"].startswith("Wait for the previous"):
                return False
            assert result["state"] == "starting", result.get("error", "Start failed")
            return True

        wait(starting)

        def running():
            status = host()
            if status["state"] == "error":
                raise RuntimeError(status["error"])
            return status if status["state"] == "running" else None

        status = wait(running, 60)
        assert status["booking"] == show and status["phone"] == "http://127.0.0.1:8793"
        assert not status["cert"] and re.fullmatch(r"[A-Za-z0-9_-]{43}", status["key"])
        assert (local / room).is_file() and not list(local.glob("*.json"))
        return status

    def api(station, action, **fields):
        return post(station["origin"], "/api", {"Authorization": "Bearer " + station["key"]},
                    dict(show=show, action=action, **fields))

    initial = host()
    assert initial["state"] == "stopped" and "127.0.0.1" in initial["addresses"]
    assert host("start", booking=show, bind="0.0.0.0")["state"] == "error"
    desk = start()
    assert host("start", booking=show, bind="127.0.0.1")["key"] == desk["key"]
    assert host("start", booking=show + "-other", bind="127.0.0.1")["state"] == "error"
    video = planner("video", "status")
    assert video["projectName"] == "Production check" and video["router"]
    assert api(desk, "crewHost69", op="open", name="Crew QA", project=video["project"])["ok"]
    channels = api(desk, "intercom")["channels"][:1]
    pair = api(desk, "crewHost69", op="pair", name="Operator", channels=channels, whisper=True)
    png = base64.b64decode(pair["qr"], validate=True)
    assert pair["id"] and png.startswith(b"\x89PNG")
    reader = json.loads(pair["pairing"])
    assert reader["crew"] == 1 and reader["origin"] == desk["phone"] and reader["key"] != desk["key"]
    if decode_qr:
        import cv2
        import numpy
        image = cv2.imdecode(numpy.frombuffer(png, numpy.uint8), cv2.IMREAD_GRAYSCALE)
        value, _, _ = cv2.QRCodeDetector().detectAndDecode(image)
        assert value, "Failed to decode phone pairing QR"
        assert reader == json.loads(value), "Copied invitation and scanned QR disagree"

    def capture():
        frame = planner("video", "pull", **{key: video[key] for key in ("project", "session", "router")})
        return frame if frame["jpeg"] else None

    frame = wait(capture)
    planner("video", "stop")
    lease = api(desk, "rehearsal69", op="start")["lease"]
    fields = {key: frame[key] for key in ("jpeg", "grid", "program", "preview")}
    assert api(desk, "rehearsal69", op="frame", lease=lease, **fields)["ok"]
    # A busy workstation can deliver the next capture immediately after a slow one.
    assert api(desk, "rehearsal69", op="frame", lease=lease, **fields)["ok"]
    received = api(reader, "rehearsal69", op="read")
    assert received["live"] and all(received[key] == value for key, value in fields.items())
    assert api(desk, "rehearsal69", op="stop", lease=lease)["ok"]
    assert not api(reader, "rehearsal69", op="read")["live"]
    assert host("stop")["state"] == "stopped"

    def stopped():
        host()
        return port_free() and not list(local.glob("*.stop"))

    wait(stopped)
    again = start()
    assert again["key"] != desk["key"]
    account = next(person for person in api(again, "intercom")["accounts"] if person["id"] == pair["id"])
    assert account["channels"] == channels and account["whisper"]
    restored = api(again, "crewHost69", op="recall", id=pair["id"])
    assert restored == pair, "The printed invitation changed across a restart"
    assert api(reader, "login")["user"]["id"] == pair["id"]
    assert not api(reader, "rehearsal69", op="read")["live"]
    replacement = api(again, "crewHost69", op="reissue", id=pair["id"], days=2)
    assert replacement["id"] == pair["id"] and replacement["pairing"] != pair["pairing"]
    assert api(json.loads(replacement["pairing"]), "login")["user"]["id"] == pair["id"]
    try:
        api(reader, "login")
    except RuntimeError as error:
        assert "HTTP 401" in str(error)
    else:
        raise AssertionError("The old invitation survived reissue")
    # Leave this disposable host running to exercise parent shutdown.


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("windows", type=Path)
    parser.add_argument("--qr", action="store_true", help="Decode pairing and read with a phone credential")
    args = parser.parse_args()
    package = args.windows.resolve()
    exe = package / "LiveEventTest/Binaries/Win64/LiveEventTest.exe"
    if not __debug__ or os.name != "nt" or not exe.is_file() or not (package / "ShowServer/PlannerCrew.exe").is_file():
        parser.error("Use Windows, ordinary Python with assertions and the packaged Development Windows directory.")
    # The automation entry point is compiled out of Shipping and only runs unattended.
    with exe.open("rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as data:
        if data.find("TSAVPlannerBridge".encode("utf-16le")) < 0:
            parser.error("Development automation unavailable. No application started.")
    if not port_free():
        parser.error("Local port 8793 is in use. No application started.")

    root = Path(tempfile.mkdtemp(prefix="CrewHostQA-"))
    print("Isolated QA folder", root, flush=True)
    user, temp, local = root / "User", root / "Tmp", root / "Local"
    for directory in (user, temp, local):
        directory.mkdir()
    crew = local / "TenthSon/Crew"
    log = root / "Runtime.log"
    bridge = user / "Saved/PlannerLocal.txt"
    env = dict(os.environ, LOCALAPPDATA=str(local), TEMP=str(temp), TMP=str(temp))
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = 0
    command = [str(exe), "-Unattended", "-RenderOffscreen", "-nopsoPrecache", "-NoShaderPipelineCache",
               "-ini:Engine:[SystemSettings]:r.PSOPrecaching=0", "-windowed", "-ResX=1280", "-ResY=720",
               "-NoSplash", "-NoSound", "-TSAVPlannerQA", "-TSAVPlannerWindowQA", "-TSAVPlannerBridge",
               "-abslog=" + str(log), "-UserDir=" + str(user)]
    app = subprocess.Popen(command, cwd=exe.parent, env=env, startupinfo=info, creationflags=subprocess.CREATE_NO_WINDOW)
    try:
        check(app, crew, bridge, args.qr)
    finally:
        bridge.parent.mkdir(parents=True, exist_ok=True)
        bridge.with_name("StopPlanner.txt").touch()
        try:
            app.wait(timeout=45)
        finally:
            bridge.unlink(missing_ok=True)
    assert app.returncode == 0
    wait(port_free)
    assert not list(crew.glob("*.json")) and not list(crew.glob("*.stop"))
    assert not re.search("Fatal error|Assertion failed|ensure condition", log.read_text("utf8", errors="replace"), re.I)
    print("TSAV_CREW_HOST_PASS pairedRead=1 scanned=%d restart=1 recall=1 reissue=1 scoped=1 parentExit=1 ticketCleanup=1" % args.qr)


if __name__ == "__main__":
    main()
