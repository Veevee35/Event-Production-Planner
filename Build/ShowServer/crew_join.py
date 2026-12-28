"""One Windows desk joining one explicitly paired LAN host, never a general proxy."""
import base64
import contextlib
import http.client
import ipaddress
import json
import re
import select
import socket
import ssl
import threading

import server


class Endpoint:
    def __init__(self, invite):
        if not isinstance(invite, dict) or set(invite) != {"origin", "cert"}:
            raise ValueError("Expected a public crew server address and certificate.")
        self.origin = invite["origin"]
        match = re.fullmatch(r"https://([0-9.]{7,15}):8793", self.origin)
        address = ipaddress.IPv4Address(match[1]) if match else None
        if not address or not any(address in ipaddress.ip_network(net)
                                  for net in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")):
            raise ValueError("Choose a private network crew server.")
        self.address = str(address)
        self.cert = base64.b64decode(invite["cert"], validate=True)
        self.context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        self.context.minimum_version = ssl.TLSVersion.TLSv1_2
        self.context.load_verify_locations(cadata=self.cert)

    def connect(self):
        # Check IP SAN and validity against the supplied anchor, then require
        # that exact certificate before sending any crew credentials or data.
        peer = http.client.HTTPSConnection(self.address, 8793, context=self.context, timeout=5)
        try:
            peer.connect()
            if peer.sock.getpeercert(binary_form=True) != self.cert:
                raise ssl.SSLError("The crew certificate changed.")
            peer.sock.settimeout(15)
            return peer
        except Exception:
            peer.close()
            raise


class Relay(server.Handler):
    peer = None

    def end_headers(self):
        if self.close_connection and self.command != "GET":
            self.send_header("Connection", "close")
        super().end_headers()

    def finish(self):
        if self.peer:
            self.peer.close()
        super().finish()

    def allowed(self, path):
        self.close_connection = True
        if self.path != path:
            self.output(404)
            return False
        app = re.fullmatch(r"http://127\.0\.0\.1:([1-9]\d{0,4})", self.headers.get("Origin", ""))
        if (not app or int(app[1]) > 65535 or len(self.headers.get_all("Origin")) != 1 or
                self.headers.get_all("Host") != [f"127.0.0.1:{self.server.server_port}"]):
            self.output(403)
            return False
        if "Transfer-Encoding" in self.headers:
            self.output(400)
            return False
        return True

    def do_OPTIONS(self):
        if self.allowed("/api"):
            self.close_connection = (self.headers.get("Connection", "").lower() == "close" or
                                     self.headers.get("Content-Length", "0") != "0")
            self.output(204)

    def upstream(self, method, path, headers, data=None):
        if not self.peer or not self.peer.sock:
            self.peer = self.server.target.connect()
        headers["Origin"] = self.headers["Origin"]
        self.peer.request(method, path, data, headers)
        return self.peer.getresponse()

    def do_POST(self):
        if not self.allowed("/api"):
            return
        auth = self.headers.get("Authorization", "")
        if not re.fullmatch(r"Bearer [A-Za-z0-9_-]{43}", auth) or len(self.headers.get_all("Authorization")) != 1:
            return self.output(401)
        size = self.headers.get("Content-Length", "")
        if (not re.fullmatch("[1-9][0-9]{0,8}", size) or int(size) > server.MAX_BODY or
                len(self.headers.get_all("Content-Length")) != 1 or
                self.headers.get_content_type() != "application/json"):
            return self.output(400)
        data = self.rfile.read(int(size))
        if len(data) != int(size):
            return self.output(400)
        try:
            with self.upstream("POST", "/api", {"Authorization": auth, "Content-Type": "application/json"}, data) as r:
                if (not (r.status == 200 or 400 <= r.status <= 599) or r.length is None
                        or r.length > server.MAX_BODY or r.headers.get_content_type() != "application/json"):
                    return self.output(502)
                body = r.read()
        except (OSError, http.client.HTTPException):
            return self.output(502, b'{"error":"Cannot contact the paired crew host. Check its network and code."}')
        self.close_connection = self.headers.get("Connection", "").lower() == "close"
        self.output(r.status, body)

    def do_GET(self):
        if not self.allowed("/channels"):
            return
        key = self.headers.get("Sec-WebSocket-Key", "")
        if (not re.fullmatch("[A-Za-z0-9+/]{22}==", key) or self.headers.get("Sec-WebSocket-Version") != "13"
                or self.headers.get("Upgrade", "").lower() != "websocket"
                or "upgrade" not in [s.strip().lower() for s in self.headers.get("Connection", "").split(",")]
                or self.headers.get("Content-Length", "0") != "0"):
            return self.output(400)
        try:
            with self.upstream("GET", "/channels", {
                "Upgrade": "websocket", "Connection": "Upgrade",
                "Sec-WebSocket-Version": "13", "Sec-WebSocket-Key": key
            }) as r:
                accept = r.getheader("Sec-WebSocket-Accept", "")
                if r.status != 101 or not self.peer.sock or not re.fullmatch("[A-Za-z0-9+/]{27}=", accept):
                    return self.output(502)
        except (OSError, http.client.HTTPException):
            return self.output(502)
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        local, remote = self.connection, self.peer.sock
        local.settimeout(3)
        remote.settimeout(3)
        try:
            while not self.server.stopped.is_set():
                ready = select.select([local, remote], [], [], 0 if remote.pending() else 0.5)[0]
                if remote.pending() and remote not in ready:
                    ready.append(remote)
                for src in ready:
                    data = src.recv(65536)
                    if not data:
                        return
                    (remote if src is local else local).sendall(data)
        except OSError:
            pass


@contextlib.contextmanager
def join(folder, ticket):
    if ticket.parent != folder:
        raise ValueError("Unexpected invite location.")
    path = ticket.with_suffix(".invite")
    try:
        if path.stat().st_size > 8192:
            raise ValueError("Invalid crew invitation.")
        target = Endpoint(json.loads(path.read_text(encoding="utf-8-sig")))
    finally:
        path.unlink(missing_ok=True)
    with contextlib.closing(target.connect()):
        pass
    with server.ProductionServer(("127.0.0.1", 0), Relay) as listener:
        listener.target = target
        listener.stopped = threading.Event()
        thread = threading.Thread(target=listener.serve_forever, args=(0.12,), daemon=True)
        thread.start()
        try:
            yield dict(origin=f"http://127.0.0.1:{listener.server_port}", key="relay", phone=target.origin, cert="")
        finally:
            listener.stopped.set()
            listener.shutdown()
            thread.join()
