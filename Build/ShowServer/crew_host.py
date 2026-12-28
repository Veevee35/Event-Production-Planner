"""Private child of the Windows planner. No browser portal, shell commands, or saved cleartext crew keys."""
import argparse
import base64
import contextlib
import ctypes
import datetime as dt
import io
import ipaddress
import json
import os
from pathlib import Path
import re
import secrets
import socket
import ssl
import tempfile
import threading
import time

import segno
import server
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID, ExtendedKeyUsageOID


class AppOnly(server.Handler):
    def do_GET(self):
        if self.path != "/channels":
            return self.output(404)
        return super().do_GET()


class Station(server.ProductionServer):
    owner = True

    def server_close(self):
        if not self.owner:
            self.monitor = None
        super().server_close()


def adapter(value):
    address = ipaddress.IPv4Address(value)
    if not any(address in ipaddress.ip_network(n) for n in
               ("127.0.0.1/32", "10.0.0.0/8", "192.168.0.0/16", "172.16.0.0/12")):
        raise ValueError("Select a private adapter.")
    return str(address)


def tls_context(folder, address):
    secret = ec.generate_private_key(ec.SECP256R1())
    subject = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "Event Production Planner")])
    now = dt.datetime.now(dt.timezone.utc)
    cert = (x509.CertificateBuilder().subject_name(subject).issuer_name(subject)
            .public_key(secret.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now-dt.timedelta(minutes=10)).not_valid_after(now+dt.timedelta(days=30))
            .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address(address))]), False)
            .add_extension(x509.BasicConstraints(ca=False, path_length=None), True)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), False)
            .sign(secret, hashes.SHA256()))
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        pem = Path(temp) / "listener.pem"
        pem.write_bytes(cert.public_bytes(serialization.Encoding.PEM) + secret.private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        ctx.load_cert_chain(pem)
    return ctx, base64.b64encode(cert.public_bytes(serialization.Encoding.DER)).decode("ascii")


def operator(path):
    if not path.exists():
        return server.init(path, "Show control")
    server.upgrade(path)
    key = secrets.token_urlsafe(32)
    with server.connection(path) as db:
        db.execute("BEGIN IMMEDIATE")
        row = db.execute("SELECT id FROM account WHERE role='admin' AND revoked=0 ORDER BY rowid LIMIT 1").fetchone()
        if not row:
            raise ValueError("No show control account.")
        db.execute("UPDATE account SET digest=?,expires=? WHERE id=?", (server.digest(key), int(time.time())+2592000, row[0]))
        db.commit()
    return key


class CrewDesk:
    def __init__(self, database, origin, certificate):
        self.db, self.phone, self.cert = database, origin, certificate
        self.lock = threading.RLock()

    def run(self, key, req, remote):
        with server.connection(self.db) as db:
            user = server.authenticated(db, key)
        server.need(user["role"] == "admin" and remote == "127.0.0.1", "Use the hosting planner.", 403)
        show = server.text(req.get("show"), 2000)
        op = req.get("op")
        def api(action, **fields):
            return server.request(self.db, key, dict(action=action, **fields))
        with self.lock:
            if op == "open":
                name = server.text(req.get("name"), 2048)
                venue = server.text(req.get("venue", ""), 2048, True)
                project = server.text(req.get("project", ""), 96, True)
                doc = dict(id=show, name=name, venue=venue, identity=project, items=[], events=[])
                tag = api("login")["tag"]
                if tag == "0":
                    api("seed", tag=tag, db=dict(shows=[doc], stock=[]))
                else:
                    with server.connection(self.db) as db:
                        current = server.booking(server.latest(db), show)
                    if any(current.get(k) != doc[k] for k in ("name", "venue", "identity")):
                        api("save", tag=tag, db=dict(shows=[doc], stock=[]))
                # Publish only the crew-facing room. Never copy budgets, client data, or paths.
                with server.connection(self.db) as db:
                    row = db.execute("SELECT data FROM packet WHERE booking=? AND current=1 AND audience='field'", (show,)).fetchone()
                if not row or json.loads(row[0]).get("show") != name or json.loads(row[0]).get("venue") != venue:
                    api("publish", show=show, tag=api("login")["tag"], audience="field",
                        details=dict(id=show, version=1, show=name, venue=venue, warehouse="",
                                     events=[], tasks=[], trips=[], cables=[], units=[]))
                return dict(ok=True)
            if op == "pair":
                plan = api("intercom", show=show)
                name = server.text(req.get("name"), 24).strip()
                channels = req.get("channels")
                server.need(isinstance(channels, list) and channels and all(x in plan["channels"] for x in channels),
                            "Choose at least one channel.")
                issued = api("grant", name=name, role="technician", show=show, days=req.get("days", 1))
                try:
                    api("intercom", show=show, op="assign", id=issued["id"], channels=channels,
                        version=plan["version"], whisper=req.get("whisper") is True)
                    pairing = dict(crew=1, origin=self.phone, key=issued["key"])
                    if self.cert:
                        pairing["cert"] = self.cert
                    code = segno.make_qr(json.dumps(pairing, separators=(",", ":")), error="M")
                    png = io.BytesIO()
                    code.save(png, kind="png", scale=5)
                    return dict(id=issued["id"], qr=base64.b64encode(png.getvalue()).decode("ascii"))
                except Exception:
                    api("revoke", id=issued["id"])
                    raise
            raise server.Problem("Choose a hosting operation.", 422)


@contextlib.contextmanager
def host(folder, room, address, port=8793):
    address = adapter(address)
    folder.mkdir(parents=True, exist_ok=True)
    db = folder / (room + ".sqlite3")
    local = "127.0.0.1"
    with contextlib.ExitStack() as stack:
        phone = stack.enter_context(Station((address, port), AppOnly))
        key = operator(db)
        phone.database = db
        port = phone.server_port
        cert = ""
        if address != local:
            tls, cert = tls_context(folder, address)
            phone.socket = tls.wrap_socket(phone.socket, server_side=True, do_handshake_on_connect=False)
        origin = ("https" if cert else "http") + f"://{address}:{port}"
        desktop = stack.enter_context(Station((local, 0), AppOnly))
        desktop.owner = False
        desktop.monitor = phone.monitor
        desktop.returns = phone.returns
        desktop.crew_desk = CrewDesk(db, origin, cert)
        for http in (phone, desktop):
            worker = threading.Thread(target=http.serve_forever, args=(0.12,), daemon=True)
            worker.start()
            stack.callback(http.shutdown)
        yield dict(phone=origin, origin=f"http://{local}:{desktop.server_port}", key=key, cert=cert)


def main():
    options = argparse.ArgumentParser()
    options.add_argument("--ticket", required=True)
    options.add_argument("--room", required=True)
    options.add_argument("--bind", required=True)
    options.add_argument("--parent", required=True, type=int)
    args = options.parse_args()
    if not all(re.fullmatch("[a-fA-F0-9]{32,64}", k) for k in (args.ticket,args.room)):
        raise SystemExit(2)
    folder = Path(os.environ["LOCALAPPDATA"]) / "TenthSon" / "Crew"
    folder.mkdir(parents=True, exist_ok=True)
    ticket = folder / (args.ticket + ".json")
    end = ticket.with_suffix(".stop")
    temp = ticket.with_suffix(".tmp")
    def publish(data):
        temp.write_text(json.dumps(data), encoding="utf8")
        os.replace(temp, ticket)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.OpenProcess.restype = ctypes.c_void_p
    parent = ctypes.c_void_p(kernel.OpenProcess(0x00100000, False, args.parent))
    if not parent:
        raise SystemExit(3)
    def running():
        return not end.exists() and kernel.WaitForSingleObject(parent, 200) == 258
    try:
        if running():
            with host(folder, args.room, args.bind) as data:
                if running():
                    publish(data)
                    deadline = time.monotonic() + 90
                    while running():
                        if ticket.exists() and time.monotonic() > deadline:
                            break
    except Exception as exc:
        publish(dict(error="Port 8793 is unavailable. Close the practice room or choose another adapter."
                     if isinstance(exc, OSError) else "Cannot start the crew service. Check the booking and local data folder."))
        for _ in range(100):
            if not running() or not ticket.exists():
                break
    finally:
        kernel.CloseHandle(parent)
        for file in (ticket, end, temp):
            file.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
