"""Disposable two-station rehearsal for Event Production Planner Crew."""
import argparse
import base64
import contextlib
import hashlib
import http.client
import io
import ipaddress
import json
import os
from pathlib import Path
from http.server import ThreadingHTTPServer
import secrets
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import webbrowser
import zipfile

HERE = Path(__file__).resolve().parent
USB = "127.0.0.1"
PORT = 8793
TITLE = "Opening rehearsal"
WHEEL = "segno-1.6.6-py3-none-any.whl"
sys.dont_write_bytecode = True


def load_server(directory):
    root = HERE.parent.parent / "Build" / "ShowServer"
    if not (root / "server.py").is_file():
        kit = HERE / "PlannerServer.zip"
        if not kit.is_file():
            raise RuntimeError("Extract the complete Crew practice kit before starting.")
        if hashlib.sha256(kit.read_bytes()).hexdigest() != (
                "88ab0930ec09e6548a78a9e49b4451e800cdce76a9adecd1d81f2fa5eb68a3a0"):
            raise RuntimeError("Expected the original PlannerServer.zip from Planner 6.10.0.")
        root = Path(directory) / "server"
        with zipfile.ZipFile(kit) as archive:
            archive.extractall(root)
    sys.path.insert(0, str(root))
    import server
    # The second run in the same window uses new, temporary static assets.
    if not server.ROOT.exists():
        server.ROOT = root
    return server


def live(server, db, key, op, **kwargs):
    return server.request(db, key, dict(action="live", show="set", op=op,
                                        nonce=secrets.token_hex(12), **kwargs))


def seed(server, path):
    """Use only a new private database. Leave every existing project untouched."""
    path = Path(path)
    if path.exists():
        raise FileExistsError("Practice requires a new temporary database.")
    admin = server.init(path, "Show caller")
    show = dict(id="set", name=TITLE, venue="Practice stage", events=[], items=[])
    server.request(path, admin, dict(action="seed", tag="0", db=dict(stock=[], shows=[show])))

    def grant(name):
        return server.request(path, admin, dict(action="grant", role="technician", name=name,
                                                show="set", days=1))["key"]

    phone, desktop = grant("Camera phone"), grant("FOH desk")
    details = dict(id="set", version=1, show=TITLE, venue=show["venue"], warehouse="Practice",
                   events=[], trips=[], units=[], cables=[], tasks=[
                       dict(id="headsets", key="comms", name="Check headsets on Production",
                            done=False, department="Camera")])
    server.request(path, admin, dict(action="publish", tag="1", show="set", audience="field",
                                     details=details))
    live(server, path, phone, "station", department="Camera")
    cues = [dict(title="Camera 1 • Wide on stage", departments=["Camera"]),
            dict(title="Host walk-on", departments=["Camera", "Lighting", "Audio"], seconds=12),
            dict(title="Camera 2 • Host at lectern", departments=["Camera", "Video"])]
    board = live(server, path, admin, "add", version=0, cues=cues)
    live(server, path, admin, "call", version=board["version"], phase="Standby")
    return phone, desktop, admin


def addresses():
    ranges = [ipaddress.ip_network(net) for net in ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")]
    try:
        candidates = socket.gethostbyname_ex(socket.gethostname())[2]
    except OSError:
        candidates = []
    return sorted({ip for ip in candidates if any(ipaddress.ip_address(ip) in net for net in ranges)},
                  key=lambda ip: (not ip.startswith("192.168."), ip))


def certificate(folder, ip):
    # No OS key store changes. The QR carries this session's public leaf only.
    git = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Git"
    candidates = [git / "mingw64/bin/openssl.exe", git / "usr/bin/openssl.exe"]
    openssl = next((str(x) for x in candidates if x.exists()), shutil.which("openssl"))
    if not openssl:
        raise RuntimeError("Wi-Fi practice needs OpenSSL (included in Git for Windows). Try USB.")
    key, cert = folder / "private.pem", folder / "leaf.pem"
    config = folder / "leaf.cnf"
    config.write_text("[req]\ndistinguished_name=dn\nprompt=no\nx509_extensions=ext\n"
                      "[dn]\nCN=Crew rehearsal\n[ext]\nbasicConstraints=critical,CA:FALSE\n"
                      "keyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\n"
                      f"subjectAltName=IP:{ipaddress.IPv4Address(ip)}\n", encoding="ascii")
    subprocess.run([openssl, "req", "-config", str(config), "-x509", "-newkey", "ec",
                    "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-sha256",
                    "-days", "1", "-keyout", str(key), "-out", str(cert)], timeout=15,
                   check=True, capture_output=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.load_cert_chain(cert, key)
    key.unlink()
    der = ssl.PEM_cert_to_DER_cert(cert.read_text(encoding="ascii"))
    return context, base64.b64encode(der).decode("ascii")


def qr_png(pairing, max_size=430):
    wheel = HERE / "lib" / WHEEL
    if wheel.exists():
        if hashlib.sha256(wheel.read_bytes()).hexdigest() != (
                "28c7d081ed0cf935e0411293a465efd4d500704072cdb039778a2ab8736190c7"):
            raise RuntimeError("Restore the original QR library from the practice kit.")
        if str(wheel) not in sys.path:
            sys.path.insert(0, str(wheel))
    try:
        import segno
    except ImportError as e:
        raise RuntimeError("Extract the complete kit with its lib folder or install segno 1.6.6.") from e
    code = segno.make_qr(json.dumps(pairing, separators=(",", ":")), error="M")
    image = io.BytesIO()
    code.save(image, kind="png", scale=max(3, max_size // code.symbol_size()[0]))
    return image.getvalue()


def bind(server, address):
    # The stock handler uses long-lived channel sockets. Tear those down too
    # when the operator stops practice, before deleting the SQLite directory.
    class Listener(server.ProductionServer):
        daemon_threads = False

        def __init__(self):
            self.clients = set()
            self.lock = threading.Lock()
            super().__init__(address, server.Handler)

        def process_request(self, sock, client):
            with self.lock:
                self.clients.add(sock)
            super().process_request(sock, client)

        def shutdown_request(self, request):
            with self.lock:
                self.clients.discard(request)
            super().shutdown_request(request)

        def disconnect_all(self):
            with self.lock:
                for sock in self.clients:
                    with contextlib.suppress(OSError):
                        sock.shutdown(socket.SHUT_RDWR)

        def server_close(self):
            if getattr(self, "shared", False):
                # Close this listener's clients before clearing the shared
                # recorder. The phone listener owns that recorder.
                ThreadingHTTPServer.server_close(self)
            else:
                super().server_close()

    return Listener()


class Host:
    def __init__(self, address, port=PORT, *, test_tls=False):
        if address != USB and address not in addresses():
            raise ValueError("Select a private IPv4 address assigned to this PC.")
        self._stack = contextlib.ExitStack()
        try:
            temp = Path(self._stack.enter_context(tempfile.TemporaryDirectory(prefix="Crew-Practice-")))
            self.server = load_server(temp)
            self.db = temp / "practice.sqlite3"
            self.phone, self.desktop, self.admin = seed(self.server, self.db)
            tls = address != USB or test_tls
            cert = None
            if tls:
                context, cert = certificate(temp, address)
            self.httpd = self._stack.enter_context(bind(self.server, (address, port)))
            self.httpd.database = self.db
            if tls:
                self.httpd.socket = context.wrap_socket(self.httpd.socket, server_side=True,
                                                        do_handshake_on_connect=False)
            self.origin = f"{'https' if tls else 'http'}://{address}:{self.httpd.server_port}"
            self.pairing = dict(crew=1, origin=self.origin, show="set", key=self.phone)
            if cert:
                self.pairing["cert"] = cert
            # Same live room, a separate loopback-only browser endpoint.
            self.pc = self._stack.enter_context(bind(self.server, (USB, 0)))
            self.pc.shared = True
            self.pc.monitor = self.httpd.monitor
            self.portal = f"http://{USB}:{self.pc.server_port}"
            for endpoint in (self.httpd, self.pc):
                threading.Thread(target=endpoint.serve_forever, args=(.1,), daemon=True).start()
                self._stack.callback(endpoint.disconnect_all)
                self._stack.callback(endpoint.shutdown)
            self._stack.callback(self.server.channels.invalidate, self.db, show="set")
        except BaseException:
            self.close()
            raise

    def close(self):
        self._stack.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def board(self):
        return live(self.server, self.db, self.admin, "poll")

    def call(self, phase):
        return live(self.server, self.db, self.admin, "call", phase=phase, version=self.board()["version"])


def self_test():
    """No dialogs, browser, firewall changes or external interfaces."""
    for tls in (False, True):
        with Host(USB, 0, test_tls=tls) as host:
            if tls:
                raw = base64.b64decode(host.pairing["cert"], validate=True)
                trusted = ssl.create_default_context(cadata=ssl.DER_cert_to_PEM_cert(raw))
                phone = http.client.HTTPSConnection(USB, host.httpd.server_port, timeout=5, context=trusted)
            else:
                phone = http.client.HTTPConnection(USB, host.httpd.server_port, timeout=5)
            desk = http.client.HTTPConnection(USB, host.pc.server_port, timeout=5)

            def api(client, auth, action, **kwargs):
                client.request("POST", "/api", json.dumps(dict(action=action, **kwargs)),
                               {"Authorization": "Bearer " + auth, "Content-Type": "application/json"})
                response = client.getresponse()
                assert response.status == 200, (action, response.status)
                return json.loads(response.read())

            with contextlib.closing(phone), contextlib.closing(desk):
                assert host.phone != host.desktop and len(host.phone) == len(host.desktop) == 43
                assert host.pairing["key"] == host.phone and host.pairing["show"] == "set"
                assert qr_png(host.pairing).startswith(b"\x89PNG")
                desk.request("GET", "/")
                assert b"Open your booking" in desk.getresponse().read()
                for client, key in ((phone, host.phone), (desk, host.desktop)):
                    who = api(client, key, "login")["user"]
                    assert who["role"] == "technician" and who["assignment"] == "set"
                    assert api(client, key, "packet")["packet"]["data"]["show"] == TITLE
                current = api(phone, host.phone, "live", show="set", op="poll")["board"]["current"]
                assert current["phase"] == "Standby" and "Camera" in current["departments"]
                api(phone, host.phone, "live", show="set", op="ack", sequence=current["sequence"],
                    nonce="practice-test")
                assert api(desk, host.desktop, "live", show="set", op="poll")["board"]["current"]["answers"]
                assert host.call("Go")["board"]["current"]["phase"] == "Go"
        assert not host.db.parent.exists()
        print(("HTTPS" if tls else "USB") + " loopback passed: QR, field guide, two logins, cues and cleanup.")


def gui(auto_usb):
    import tkinter as tk
    from tkinter import ttk

    bg, panel, ink = "#0c1625", "#172738", "#edf5ff"
    blue, muted, amber = "#1667ac", "#b3c8df", "#ffb357"
    root = tk.Tk()
    root.title("EPP Crew   |   Practice host")
    root.configure(bg=bg)
    root.resizable(False, False)
    size = 420 if root.winfo_screenheight() >= 800 else 390
    host = None
    timer = None

    def label(parent, message, color=ink, pixels=15, bold=False, **kw):
        widget = tk.Label(parent, text=message, bg=parent["bg"], fg=color, anchor="w",
                          font=("Segoe UI", -pixels, "bold" if bold else "normal"),
                          justify="left", wraplength=410, **kw)
        widget.pack(fill="x", pady=2)
        return widget

    def button(parent, name, action, color=blue, **kw):
        widget = tk.Button(parent, text=name, command=action, cursor="hand2", bg=color, fg="white",
                           activebackground="#2480c5", activeforeground="white", disabledforeground=muted,
                           relief="flat", font=("Segoe UI", -15, "bold"), padx=14, pady=7)
        widget.pack(**kw)
        return widget

    body = tk.Frame(root, bg=bg, padx=22, pady=15)
    body.pack()
    label(body, "EPP CREW    /    PRACTICE", amber, 13, True)
    label(body, "Pair your phone and desk", ink, 25, True)
    top = tk.Frame(body, bg=bg)
    top.pack(fill="x", pady=(8, 13))
    networks = {f"Wi-Fi / LAN     {ip}": ip for ip in addresses()}
    usb = "USB only     127.0.0.1"
    networks[usb] = USB
    selected = tk.StringVar(value=usb if auto_usb else next(iter(networks)))
    choices = ttk.Combobox(top, state="readonly", textvariable=selected, values=list(networks),
                           font=("Segoe UI", -15), width=29)
    choices.pack(side="left", padx=(0, 10), ipady=4)
    card = tk.Frame(body, bg=panel, width=size, height=size)
    card.pack_propagate(False)
    card.pack(side="left")
    picture = tk.Label(card, bg=panel, fg=muted, font=("Segoe UI", -16), justify="center",
                       wraplength=size - 68)
    picture.pack(expand=True, fill="both")
    controls = tk.Frame(body, width=420, height=size, bg=bg)
    controls.pack_propagate(False)
    controls.pack(side="right", padx=(20, 0))
    foot = tk.Frame(root, bg=panel, padx=22, pady=10)
    foot.pack(fill="x")
    status = label(foot, "", muted, 14)
    status.configure(wraplength=size + 380)

    def instructions(*_):
        on_usb = selected.get() == usb
        message = ("USB mode\n\nConnect your phone by USB and forward TCP 8793 with adb reverse. "
                   "Only this computer can reach the practice host directly."
                   if on_usb else "Wi-Fi mode\n\nChoose the PC address on the same private network as your phone. "
                   "Practice opens TCP 8793 only on that address.")
        picture.configure(text=message, image="")
        picture.image = None
        status.configure(text="Each run creates a temporary booking and fresh keys. Stop practice to disconnect both stations.", fg=muted)

    def open_portal():
        if not host:
            return
        root.clipboard_clear()
        root.clipboard_append(host.desktop)
        webbrowser.open(host.portal)
        status.configure(text="Desk key copied. Paste it in Access key and choose Sign in.", fg=ink)

    def call():
        try:
            host.call(next_call["text"])
            refresh()
        except Exception as e:
            status.configure(text=str(e), fg=amber)

    def refresh():
        nonlocal timer
        if timer is not None:
            root.after_cancel(timer)
            timer = None
        if host is None:
            return
        try:
            data = host.board()["board"]
            current = data["current"]
            answered = bool(current["answers"])
            caption = "Acknowledged" if answered else "Awaiting reply" if current["targets"] else "No Camera station"
            cue.configure(text=current["phase"] + "   /   " + current["title"] + "\n" + caption)
            upcoming = current["phase"] == "Go"
            next_call.configure(text="Standby" if upcoming else "Go",
                                state="disabled" if upcoming and not data["cues"] else "normal")
            count = host.server.channels.metrics(host.db)["connected"]
            connections.configure(text=f"{count} / 2 on comms")
        except Exception:
            status.configure(text="Could not read the practice room. Stop and start a new session.", fg=amber)
        timer = root.after(900, refresh)

    def stop():
        nonlocal host
        if host is not None:
            old, host = host, None
            old.close()
        refresh()
        start_button.configure(text="Start practice", bg=blue)
        choices.configure(state="readonly")
        connections.configure(text="")
        phone_origin.configure(text="Start practice to generate a pairing code.")
        portal_origin.configure(text="")
        key.configure(state="normal")
        key.delete(0, "end")
        key.configure(state="readonly")
        portal_button.configure(state="disabled")
        cue.configure(text="Camera 1 • Wide on stage")
        next_call.configure(state="disabled", text="Go")
        instructions()

    def toggle():
        nonlocal host
        if host is not None:
            stop()
            return
        try:
            host = Host(networks[selected.get()])
            image = tk.PhotoImage(data=base64.b64encode(qr_png(host.pairing, size)))
            picture.configure(image=image, text="")
            picture.image = image
        except Exception as e:
            stop()
            status.configure(text=f"Could not start practice. {e}", fg=amber)
            return
        choices.configure(state="disabled")
        start_button.configure(text="Stop practice", bg="#983d43")
        phone_origin.configure(text=host.origin)
        portal_origin.configure(text=host.portal)
        key.configure(state="normal")
        key.insert(0, host.desktop)
        key.configure(state="readonly")
        portal_button.configure(state="normal")
        status.configure(text="Keep this code private. Use headphones on both stations. Stop practice to discard this room.", fg=ink)
        refresh()

    start_button = button(top, "Start practice", toggle, side="left")
    connections = label(top, "", "#6de2ba", 15, True)
    connections.pack_configure(side="right")
    label(controls, "1   /   Camera phone", ink, 18, True)
    phone_origin = label(controls, "", "#7dccff", 14)
    label(controls, "Scan the code in EPP Crew. Choose Camera on the phone to receive the next calls.", muted, 14)
    label(controls, "2   /   FOH desk", ink, 18, True)
    portal_origin = label(controls, "", "#7dccff", 14)
    key = tk.Entry(controls, font=("Consolas", -14), fg=ink, readonlybackground=panel,
                   relief="flat", width=46)
    key.pack(fill="x", ipady=3, pady=3)
    portal_button = button(controls, "Copy desk key & open portal", open_portal, fill="x", pady=4)
    label(controls, "Paste the desk key and sign in. In Crew channels, join Production and choose Join voice.", muted, 14)
    cuebar = tk.Frame(controls, bg=panel, padx=8, pady=6)
    cuebar.pack(fill="x", pady=5)
    next_call = button(cuebar, "Go", call, side="right")
    cue = label(cuebar, "", amber, 14, True)
    choices.bind("<<ComboboxSelected>>", instructions)
    stop()
    if auto_usb:
        toggle()
    try:
        root.mainloop()
    finally:
        if host is not None:
            host.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--usb", action="store_true", help="Start immediately on loopback port 8793.")
    parser.add_argument("--self-test", action="store_true", help="Run the disposable loopback smoke tests.")
    args = parser.parse_args()
    if args.self_test:
        self_test()
    else:
        gui(args.usb)
