"""Optional local read-only SNMP adapter for the Network > Monitor page.

Poll only operator-listed interfaces on the production LAN. The browser can
read cached metrics. It has no way to supply a query, address or credential.
"""
import argparse
import ipaddress
import json
import re
import secrets
import shutil
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

PORT = 38272
PRIVATE = tuple(map(ipaddress.ip_network, ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')))
IF = '.1.3.6.1.2.1.2.2.1.'
IFX = '.1.3.6.1.2.1.31.1.1.1.'
# ifOperStatus, ifHighSpeed, ifHCInOctets, ifHCOutOctets, ifInErrors,
# ifOutErrors and ifCounterDiscontinuityTime (RFC 2863).
FIELDS = (IF+'8.', IFX+'15.', IFX+'6.', IFX+'10.', IF+'14.', IF+'20.', IFX+'19.')
UPTIME = '.1.3.6.1.2.1.1.3.0'


def require(ok, message):
    if not ok:
        raise ValueError(message)


def configuration(doc):
    switches = doc.get('switches') if type(doc) is dict else None
    require(type(switches) is list and 0 < len(switches) <= 16, 'Provide 1 to 16 managed switches.')
    targets = {}
    for entry in switches:
        require(type(entry) is dict and set(entry) == {'address', 'ports'}, 'Use address and ports only.')
        address = entry['address']
        require(type(address) is str and any(ipaddress.IPv4Address(address) in subnet for subnet in PRIVATE)
                and address not in targets, 'Use unique private IPv4 switch addresses.')
        ports = entry['ports']
        require(type(ports) is list and 0 < len(ports) <= 256, 'Enter 1 to 256 interfaces.')
        mapping = {}
        for port in ports:
            require(type(port) is dict and set(port) == {'label', 'index'}, 'Supply a label and ifIndex for each port.')
            name, index = port['label'], port['index']
            require(type(name) is str and 0 < len(name.strip()) <= 512 and name not in mapping.values(),
                    'Specify unique planned port labels.')
            require(type(index) is int and 0 < index <= 2147483647 and index not in mapping,
                    'Replace each blank index with the unique ifIndex documented for that port.')
            mapping[index] = name
        targets[address] = mapping
    return targets


def read_batch(executable, address, indices):
    variables = [UPTIME] + [base+str(index) for index in indices for base in FIELDS]
    # Require the local Net-SNMP user's authenticated and encrypted read profile.
    # Never log tool output or put the credentials in arguments or project files.
    result = subprocess.run([executable, '-v', '3', '-l', 'authPriv', '-r', '0', '-t', '2',
                             '-OqvteU', 'udp:'+address, *variables], capture_output=True,
                            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0), timeout=6)
    values = result.stdout.splitlines()
    require(not result.returncode and len(values) == len(variables)
            and all(re.fullmatch(rb'[0-9]{1,20}', s.strip()) for s in values),
            'Read failed. Verify SNMPv3 profile, interface indices and IF-MIB counter support.')
    values = list(map(int, values))
    return {index: (values[0], *values[1+i*7:8+i*7]) for i, index in enumerate(indices)}


def measure(label, current, before, elapsed):
    uptime, status, speed, rx, tx, bad_in, bad_out, discontinuity = current
    data = dict(label=label, link=status, speed=speed, rx=None, tx=None, errors=None)
    if before and 0 < elapsed < 90 and uptime >= before[0] and discontinuity == before[7]:
        diffs = [a-b for a, b in zip(current[3:7], before[3:7])]
        if min(diffs) >= 0:
            data.update(rx=round(diffs[0]*8/elapsed/1e6, 3), tx=round(diffs[1]*8/elapsed/1e6, 3),
                        errors=diffs[2]+diffs[3])
    return data


def worker(exe, address, mapping, cache, stop):
    last = {}
    indices = list(mapping)
    while not stop.is_set():
        started = time.monotonic()
        samples = []
        try:
            for i in range(0, len(indices), 4):
                if stop.is_set():
                    return
                batch = read_batch(exe, address, indices[i:i+4])
                now = time.monotonic()
                for index, current in batch.items():
                    previous, timestamp = last.get(index, (None, now))
                    samples.append(measure(mapping[index], current, previous, now-timestamp))
                    last[index] = (current, now)
            duration = time.monotonic()-started
            cache[address] = dict(address=address, timestamp=time.time(), seconds=round(duration, 2), ports=samples)
        except (OSError, ValueError, subprocess.SubprocessError):
            last.clear()
            cache[address] = dict(address=address, timestamp=time.time(), error='No complete sample. Check Net-SNMP, switch availability and interface indices.')
        stop.wait(5)


def handler(cache, token):
    class Snapshot(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def allowed(self):
            return (self.path == '/v1/switches' and self.headers.get('Host') == '127.0.0.1:'+str(self.server.server_port)
                    and re.fullmatch(r'http://(?:127\.0\.0\.1|localhost):[0-9]{1,5}', self.headers.get('Origin', '')))

        def cors(self):
            self.send_header('Access-Control-Allow-Origin', self.headers['Origin'])
            self.send_header('Cache-Control', 'no-store')
            self.send_header('Vary', 'Origin')

        def do_OPTIONS(self):
            if not self.allowed():
                return self.send_error(403)
            self.send_response(204)
            self.cors()
            self.send_header('Access-Control-Allow-Methods', 'GET')
            self.send_header('Access-Control-Allow-Headers', 'Authorization')
            self.end_headers()

        def do_GET(self):
            if not self.allowed() or not secrets.compare_digest(
                    self.headers.get('Authorization', '').encode(), ('Bearer '+token).encode()):
                return self.send_error(403)
            data = json.dumps(list(cache.copy().values())).encode()
            self.send_response(200)
            self.cors()
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
    return Snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('file', type=Path, help='Reviewed Switch-ports.json with explicit interface indices')
    parser.add_argument('--check', action='store_true', help='Validate settings without contacting any device')
    args = parser.parse_args()
    try:
        targets = configuration(json.loads(args.file.read_text(encoding='utf-8-sig')))
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.check:
        print('Valid port map for', len(targets), 'switches. No connections made.')
        return
    exe = shutil.which('snmpget')
    if not exe or Path(exe).resolve().parent == Path.cwd().resolve():
        parser.error('Install Net-SNMP snmpget on PATH outside the current folder and configure SNMPv3 authPriv.')
    cache = {}
    token = secrets.token_urlsafe(24)
    stop = threading.Event()
    with ThreadingHTTPServer(('127.0.0.1', PORT), handler(cache, token)) as server:
        for address, mapping in targets.items():
            threading.Thread(target=worker, args=(exe, address, mapping, cache, stop), daemon=True).start()
        print('Local switch monitor active. Ctrl+C stops polling.')
        print('Enter this session code in Network > Monitor:', token, flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stop.set()


if __name__ == '__main__':
    main()
