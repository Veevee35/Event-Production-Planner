"""Opt-in NDI 6 video-only confidence return for Windows. See README.md."""
import argparse
import contextlib
import ctypes as c
import io
import ipaddress
import os
import secrets
import threading
import time
from pathlib import Path

from PIL import Image, ImageDraw

from patterns import FRAME_HEADERS, GATE, PatternHandler, create_server, font


# Match the public NDI 6 x64 ABI. The runtime must already be on this PC.
class Sender(c.Structure):
    _fields_ = [("name", c.c_char_p), ("url", c.c_char_p)]


class Settings(c.Structure):
    _fields_ = [("sender", Sender), ("color", c.c_int), ("bandwidth", c.c_int),
                ("fields", c.c_bool), ("name", c.c_char_p)]


class Frame(c.Structure):
    _fields_ = [("width", c.c_int), ("height", c.c_int), ("fourcc", c.c_uint32),
                ("numerator", c.c_int), ("denominator", c.c_int), ("aspect", c.c_float),
                ("format", c.c_int), ("timecode", c.c_int64), ("data", c.c_void_p),
                ("stride", c.c_int), ("metadata", c.c_void_p), ("timestamp", c.c_int64)]


@contextlib.contextmanager
def runtime():
    if os.name != "nt" or c.sizeof(c.c_void_p) != 8:
        raise RuntimeError("Use 64-bit Windows Python with NDI 6 Runtime installed.")
    if [c.sizeof(x) for x in (Sender, Settings, Frame)] != [16, 40, 72]:
        raise RuntimeError("Incompatible data layout.")
    base = Path(os.environ["ProgramFiles"]) / "NDI"
    dll = base / "NDI 6 Runtime" / "v6" / "Processing.NDI.Lib.x64.dll"
    if not dll.is_file():
        raise RuntimeError("Install the NDI 6 Runtime on the Windows sending PC first.")
    api = c.CDLL(str(dll))
    void, pointer, integer = None, c.c_void_p, c.c_uint32
    for name, result, params in (
        ("initialize", c.c_bool, []), ("destroy", void, []),
        ("find_create_v2", pointer, [pointer]), ("find_destroy", void, [pointer]),
        ("find_wait_for_sources", c.c_bool, [pointer, integer]),
        ("find_get_current_sources", c.POINTER(Sender), [pointer, c.POINTER(integer)]),
        ("recv_create_v3", pointer, [c.POINTER(Settings)]), ("recv_destroy", void, [pointer]),
        ("recv_capture_v3", c.c_int, [pointer, c.POINTER(Frame), pointer, pointer, integer]),
        ("recv_free_video_v2", void, [pointer, c.POINTER(Frame)]),
    ):
        operation = getattr(api, "NDIlib_" + name)
        operation.argtypes, operation.restype = params, result
    if not api.NDIlib_initialize():
        raise RuntimeError("NDI initialization failed.")
    try:
        yield api
    finally:
        api.NDIlib_destroy()


def discover(api):
    search = api.NDIlib_find_create_v2(None)
    if not search:
        raise RuntimeError("Unable to start NDI discovery.")
    try:
        end = time.monotonic() + 3
        while time.monotonic() < end:
            api.NDIlib_find_wait_for_sources(search, 200)
        count = c.c_uint32()
        items = api.NDIlib_find_get_current_sources(search, c.byref(count))
        # Copy bytes before destroying the finder.
        if not items:
            return []
        return [Sender(items[i].name, items[i].url) for i in range(count.value) if items[i].name]
    finally:
        api.NDIlib_find_destroy(search)


def choose(sources, name):
    matches = [s for s in sources if s.name == name.encode("utf-8")]
    if len(matches) != 1:
        raise ValueError("Use --list and choose one exact, unique sender name.")
    return matches[0]


def jpeg(picture):
    data = io.BytesIO()
    picture.save(data, format="JPEG", quality=75)
    return data.getvalue()


def convert(frame):
    w, h, stride = frame.width, frame.height, frame.stride
    if (not frame.data or frame.fourcc.to_bytes(4, "little") not in (b"BGRX", b"BGRA")
            or not 1 <= w <= 4096 or not 1 <= h <= 2160 or not w * 4 <= stride <= 32768):
        raise ValueError("Expected BGRX or BGRA video up to 4096 by 2160 pixels.")
    pixels = c.string_at(frame.data, stride * (h - 1) + w * 4)
    picture = Image.frombytes("RGB", (w, h), pixels, "raw", "BGRX", stride, 1)
    picture.thumbnail((960, 540), Image.Resampling.BILINEAR)
    return jpeg(picture)


def lost_picture():
    picture = Image.new("RGB", (960, 540), "#0a101a")
    ImageDraw.Draw(picture).text((480, 270), "NO NDI SIGNAL", fill="#ff9548", font=font(50), anchor="mm")
    return jpeg(picture)


class Return:
    """One decoder per sender. A slow handset can only drop its own frames."""

    def __init__(self):
        self.stop = threading.Event()
        self.changed = threading.Condition()
        self.sequence = 0
        self.image = None
        self.path = "/" + secrets.token_urlsafe(20) + ".mjpg"
        self.failure = None

    def publish(self, data):
        with self.changed:
            self.image = data
            self.sequence += 1
            self.changed.notify_all()

    def capture(self, api, receiver):
        try:
            blank = lost_picture()
            next_frame = last_video = 0
            while not self.stop.is_set():
                frame = Frame()
                result = api.NDIlib_recv_capture_v3(receiver, c.byref(frame), None, None, 200)
                now = time.monotonic()
                if result == 1:
                    try:
                        if now >= next_frame:
                            self.publish(convert(frame))
                            next_frame = now + .095
                            last_video = now
                    finally:
                        api.NDIlib_recv_free_video_v2(receiver, c.byref(frame))
                elif result == 4:
                    raise RuntimeError("NDI capture failed.")
                elif now - last_video > 1.25 and now >= next_frame:
                    self.publish(blank)
                    next_frame = now + .35
        except Exception as exc:
            self.failure = exc
            self.stop.set()


class LiveHandler(PatternHandler):
    def do_GET(self):
        feed = self.server.feed
        if self.path != feed.path:
            self.send_error(404)
            return
        if not GATE.acquire(blocking=False):
            self.send_error(503)
            return
        try:
            self.connection.settimeout(5)
            self.send_response(200)
            self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
            self.send_header("Cache-Control", "private, no-store")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Connection", "close")
            self.end_headers()
            seen = 0
            while not feed.stop.is_set():
                with feed.changed:
                    if not feed.changed.wait_for(lambda: feed.sequence != seen, 3):
                        break
                    seen, data = feed.sequence, feed.image
                self.wfile.write(FRAME_HEADERS % len(data) + data + b"\r\n")
        except OSError:
            pass
        finally:
            GATE.release()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--list", action="store_true", help="List senders without opening a receiver or HTTPS port")
    mode.add_argument("--source", help="Exact display name from --list")
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8794)
    parser.add_argument("--cert", type=Path)
    parser.add_argument("--key", type=Path)
    args = parser.parse_args()
    if args.source is not None:
        if not args.source.strip() or not args.cert or not args.key:
            parser.error("Supply --source, --cert and --key.")
        address = ipaddress.ip_address(args.bind)
        if not (address.is_loopback or any(address in ipaddress.ip_network(n)
                for n in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))) or address.version != 4:
            parser.error("Bind to loopback or a specific private IPv4 address.")
    with runtime() as api:
        sources = discover(api)
        if args.list:
            for item in sources:
                print("".join(ch for ch in item.name.decode("utf-8", "replace") if ch.isprintable()))
            if not sources:
                print("No NDI senders were visible.")
            return
        selected = choose(sources, args.source)
        with create_server((args.bind, args.port), args.cert, args.key, LiveHandler) as service:
            service.feed = feed = Return()
            service.timeout = .4
            config = Settings(selected, 0, 100, False, b"EPP Crew confidence")
            receiver = api.NDIlib_recv_create_v3(c.byref(config))
            if not receiver:
                raise RuntimeError("NDI receiver unavailable.")
            try:
                worker = threading.Thread(target=feed.capture, args=(api, receiver))
                worker.start()
                try:
                    print(f"Use the HTTPS certificate host with port {args.port} and this private path", feed.path, flush=True)
                    while not feed.stop.is_set():
                        service.handle_request()
                except KeyboardInterrupt:
                    pass
                finally:
                    feed.stop.set()
                    worker.join()
                if feed.failure:
                    raise feed.failure
            finally:
                api.NDIlib_recv_destroy(receiver)


if __name__ == "__main__":
    main()
