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


class _Blob(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32), ("data", ctypes.c_void_p)]


def _protect(data, *, read=False):
    """Windows DPAPI under the current user's profile. No plaintext fallback."""
    crypt = ctypes.WinDLL("crypt32", use_last_error=True)
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    operation = crypt.CryptUnprotectData if read else crypt.CryptProtectData
    buffer = ctypes.create_string_buffer(data)
    source = _Blob(len(data), ctypes.addressof(buffer))
    result = _Blob()
    # CRYPTPROTECT_UI_FORBIDDEN. Never open a credential prompt on the show PC.
    if not operation(ctypes.byref(source), None, None, None, None, 1, ctypes.byref(result)):
        raise OSError(ctypes.get_last_error(), "Cannot access this Windows profile's crew credentials.")
    try:
        return ctypes.string_at(result.data, result.size)
    finally:
        ctypes.memset(result.data, 0, result.size)
        kernel.LocalFree(ctypes.c_void_p(result.data))


def _identity(folder, address):
    # Each private adapter has an independent SAN and pin. No change on
    # restart, switching to USB and back, or opening another booking.
    address = adapter(address)
    path = folder / ("listener-" + address + ".bin")
    now = dt.datetime.now(dt.timezone.utc)
    if path.exists():
        identity = _protect(path.read_bytes(), read=True)
        cert = x509.load_pem_x509_certificate(identity)
        if cert.not_valid_after_utc > now:
            secret = serialization.load_pem_private_key(identity, password=None)
            return cert, secret
    secret = ec.generate_private_key(ec.SECP256R1())
    subject = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "Event Production Planner")])
    cert = (x509.CertificateBuilder().subject_name(subject).issuer_name(subject)
            .public_key(secret.public_key()).serial_number(x509.random_serial_number())
            .not_valid_before(now-dt.timedelta(minutes=10)).not_valid_after(now+dt.timedelta(days=3650))
            .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address(address))]), False)
            .add_extension(x509.BasicConstraints(ca=False, path_length=None), True)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), False)
            .sign(secret, hashes.SHA256()))
    protected = _protect(cert.public_bytes(serialization.Encoding.PEM) + secret.private_bytes(
        serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        pending = Path(temp) / "identity.bin"
        pending.write_bytes(protected)
        os.replace(pending, path)
    return cert, secret


def tls_context(folder, address):
    cert, secret = _identity(folder, address)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    with tempfile.TemporaryDirectory(dir=folder) as temp:
        # load_cert_chain requires a filename. Even this temporary PEM must
        # be encrypted in case the host is killed while the file exists.
        password = secrets.token_urlsafe(32).encode("ascii")
        pem = Path(temp) / "listener.pem"
        pem.write_bytes(cert.public_bytes(serialization.Encoding.PEM) + secret.private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
            serialization.BestAvailableEncryption(password)))
        ctx.load_cert_chain(pem, password=password)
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
        self.until = (x509.load_der_x509_certificate(base64.b64decode(certificate)).not_valid_after_utc.timestamp()
                      if certificate else None)
        # Only the embedded desk has a recoverable copy. Standard production
        # servers continue to store just digests. Revocation destroys the
        # protected copy in the same transaction, even via the ordinary API.
        with server.connection(self.db) as db:
            db.executescript("""
                CREATE TABLE IF NOT EXISTS crew_pairing(
                    account TEXT PRIMARY KEY, protected BLOB NOT NULL);
                CREATE TRIGGER IF NOT EXISTS crew_pairing_revoked AFTER UPDATE OF revoked,digest ON account
                BEGIN DELETE FROM crew_pairing WHERE account=NEW.id; END;
                """)
            db.execute("DELETE FROM crew_pairing WHERE account NOT IN "
                       "(SELECT id FROM account WHERE revoked=0 AND expires>?)", (time.time(),))

    def _code(self, admin_key, show, identity, *, issued=None, days=None):
        """Return the existing code, save a new one, or atomically rotate a legacy key."""
        replacing = days is not None
        with server.transaction(self.db, issued is not None or replacing) as db:
            actor = server.authenticated(db, admin_key)
            server.need(actor["role"] == "admin", "Use the hosting planner.", 403)
            row = db.execute("""
                SELECT a.name,a.expires,a.digest,p.protected FROM account a
                JOIN active_show s ON s.id=a.assignment
                LEFT JOIN crew_pairing p ON p.account=a.id
                WHERE a.assignment=? AND a.id=? AND a.role='technician' AND a.revoked=0 AND a.expires>?
                """, (show, identity, time.time())).fetchone()
            server.need(row, "This crew account is unavailable, revoked or expired.", 404)
            expires = row["expires"]
            if replacing:
                server.need(type(days) is int and 1 <= days <= 365, "Choose 1-365 days.")
                issued = secrets.token_urlsafe(32)
                expires = int(time.time()) + days * 86400
                db.execute("UPDATE account SET digest=?,expires=? WHERE id=?",
                           (server.digest(issued), expires, identity))
                db.execute("INSERT INTO audit VALUES (?,?,?,?)", (server.now(), actor["id"], "reissue", identity))
            server.need(not self.until or expires < self.until,
                        "The Wi-Fi certificate expires sooner. Choose fewer days or use USB.")
            try:
                if issued is not None:
                    key = issued
                    db.execute("INSERT INTO crew_pairing VALUES (?,?)", (identity, _protect(key.encode("ascii"))))
                else:
                    server.need(row["protected"], "No saved code for this operator. Reissue their code once.", 409)
                    key = _protect(row["protected"], read=True).decode("ascii")
            except OSError as exc:
                raise server.Problem("Cannot access this code in this Windows profile. Reissue the code.", 409) from exc
            server.need(replacing or server.digest(key) == row["digest"], "Reissue this operator's code.", 409)
            pairing = dict(crew=1, origin=self.phone, key=key)
            if self.cert:
                pairing["cert"] = self.cert
            payload = server.encode(pairing)
            code = segno.make_qr(payload, error="M")
            png = io.BytesIO()
            code.save(png, kind="png", scale=5)
        if replacing:
            server.channels.invalidate(self.db, account=identity)
        return dict(id=identity, name=row["name"], expires=expires, pairing=payload,
                    qr=base64.b64encode(png.getvalue()).decode("ascii"))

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
            if op in ("recall", "reissue"):
                identity = server.text(req.get("id"), 80)
                if op == "reissue":
                    days = req.get("days")
                    server.need(type(days) is int, "Choose 1-365 days.")
                    return self._code(key, show, identity, days=days)
                return self._code(key, show, identity)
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
                    return self._code(key, show, issued["id"], issued=issued["key"])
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
    options.add_argument("--join", action="store_true")
    options.add_argument("--room")
    options.add_argument("--bind")
    options.add_argument("--parent", required=True, type=int)
    args = options.parse_args()
    if not all(re.fullmatch("[a-fA-F0-9]{32,64}", k) for k in (args.ticket, args.ticket if args.join else (args.room or ""))):
        raise SystemExit(2)
    folder = Path(os.environ["LOCALAPPDATA"]) / "TenthSon" / "Crew"
    folder.mkdir(parents=True, exist_ok=True)
    ticket = folder / (args.ticket + ".json")
    invite = ticket.with_suffix(".invite")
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
            if args.join:
                import crew_join
                service = crew_join.join(folder, ticket)
            else:
                service = host(folder, args.room, args.bind)
            with service as data:
                if running():
                    publish(data)
                    deadline = time.monotonic() + 90
                    while running():
                        if ticket.exists() and time.monotonic() > deadline:
                            break
    except Exception as exc:
        publish(dict(error="Cannot verify this crew server. Check the invitation and network." if args.join else "Port 8793 is unavailable. Close the practice room or choose another adapter."
                     if isinstance(exc, OSError) else "Cannot start the crew service. Check the booking and local data folder."))
        for _ in range(100):
            if not running() or not ticket.exists():
                break
    finally:
        kernel.CloseHandle(parent)
        for file in (ticket, end, temp, invite):
            file.unlink(missing_ok=True)


if __name__ == "__main__":
    main()
