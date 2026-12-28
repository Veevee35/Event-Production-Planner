"""Synthetic HTTPS motion patterns for an Android Crew monitor test.

No desktop capture, recording, show data, authentication, or filesystem routes.
Launch separately from the production server and stop with Ctrl+C.
"""
import argparse
import io
import ssl
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


VIEWS = {"/program.mjpg": "Program", "/preview.mjpg": "Preview", "/multiview.mjpg": "Multiview"}
SIZE = (960, 540)
PALETTE = ["#eaeaea", "#e4dc23", "#12dbeb", "#3cdb47", "#e13bdb", "#ed4545", "#4650de"]
FRAME_HEADERS = b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %d\r\n\r\n"
GATE = threading.BoundedSemaphore(8)


def font(px):
    for path in ("DejaVuSans-Bold.ttf", "arialbd.ttf"):
        try:
            return ImageFont.truetype(path, px)
        except OSError:
            pass
    return ImageFont.load_default()


class Pattern:
    def __init__(self, feed):
        self.image = Image.new("RGB", SIZE, "#101927")
        self.draw = ImageDraw.Draw(self.image)
        self.count = 2 if feed == "Multiview" else 1
        self.width, self.height = (d // self.count for d in SIZE)
        self.clock = font(23 // self.count)
        text = font(54 // self.count)
        for i in range(self.count ** 2):
            x = i % self.count * self.width
            y = i // self.count * self.height
            cam = i + 1 if self.count == 2 else 1 + int(feed == "Preview")
            color = {1: "#ff485b", 2: "#46dda3"}.get(cam, "#415875")
            for j in range(7):
                self.draw.rectangle((x + self.width * j // 7, y, x + self.width * (j+1) // 7, y + self.height * 3 // 4),
                                    PALETTE[(j + cam - 1) % 7])
            self.draw.rectangle((x, y, x + self.width - 1, y + self.height - 1), outline=color, width=6)
            self.draw.rectangle((x + self.width//4, y + self.height//4, x + 3*self.width//4, y + self.height//2), "#101927")
            self.draw.text((x + self.width//2, y + 3*self.height//8), f"CAM {cam}", font=text, fill="white", anchor="mm")

    def frame(self, now):
        frame = self.image.copy()
        draw = ImageDraw.Draw(frame)
        for i in range(self.count ** 2):
            x = i % self.count * self.width
            y = i // self.count * self.height
            offset = x + 12 + int((now % 4)/4 * (self.width - 54))
            draw.rectangle((offset, y + self.height*4//5, offset + 30, y + self.height*4//5 + 9), "#ff9548")
            stamp = time.strftime("%H:%M:%S", time.gmtime(now))
            draw.text((x+self.width//2, y+self.height*9//10), f"TEST  {stamp}.{int(now%1 * 10)} UTC",
                      font=self.clock, fill="white", anchor="mm")
        data = io.BytesIO()
        frame.save(data, format="JPEG", quality=80)
        return data.getvalue()


class PatternHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        # Never log user-supplied paths or query strings.
        pass

    def do_GET(self):
        if self.path not in VIEWS:
            self.send_error(404)
            return
        if not GATE.acquire(blocking=False):
            self.send_error(503)
            return
        try:
            self.connection.settimeout(6)
            pattern = Pattern(VIEWS[self.path])
            self.send_response(200)
            self.send_header("Content-Type", "multipart/x-mixed-replace; boundary=frame")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Cross-Origin-Resource-Policy", "cross-origin")
            self.send_header("Connection", "close")
            self.end_headers()
            while True:
                data = pattern.frame(time.time())
                self.wfile.write(FRAME_HEADERS % len(data) + data + b"\r\n")
                time.sleep(0.1)
        except OSError:
            pass
        finally:
            GATE.release()


class PatternServer(ThreadingHTTPServer):
    def get_request(self):
        client, address = super().get_request()
        client.settimeout(6)
        return client, address

    def finish_request(self, request, client_address):
        try:
            request.do_handshake()
            super().finish_request(request, client_address)
        except OSError:
            pass

    def handle_error(self, request, client_address):
        # Avoid logging URLs, viewer addresses or details from TLS requests.
        print("A video client disconnected unexpectedly.", flush=True)


def create_server(address, cert, key, handler=PatternHandler):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.load_cert_chain(cert, key)
    server = PatternServer(address, handler)
    server.socket = context.wrap_socket(server.socket, server_side=True, do_handshake_on_connect=False)
    return server


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1", help="Select your production network interface for phone testing")
    parser.add_argument("--port", type=int, default=8792)
    parser.add_argument("--cert", required=True, type=Path)
    parser.add_argument("--key", required=True, type=Path)
    args = parser.parse_args()
    with create_server((args.bind, args.port), args.cert, args.key) as service:
        print("Test returns on", service.server_address, ", ".join(VIEWS), flush=True)
        try:
            service.serve_forever()
        except KeyboardInterrupt:
            pass
