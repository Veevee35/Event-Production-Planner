"""Event Production Planner shared workspace and role-scoped field/client API."""
import argparse
import base64
import contextlib
import datetime
import hashlib
import json
import math
from pathlib import Path
import re
import secrets
import sqlite3
import ssl
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = Path(__file__).resolve().parent
DEFAULT = Path.home() / "PlannerServer" / "operations.sqlite3"
DESK = {"admin", "planner"}
FIELD = {"technician", "warehouse"}
ROLES = DESK | FIELD | {"client"}
MAX_BODY = 96 * 1024 * 1024
SCHEMA = """
CREATE TABLE IF NOT EXISTS account(
    id TEXT PRIMARY KEY, name TEXT NOT NULL, role TEXT NOT NULL, assignment TEXT NOT NULL,
    expires INTEGER NOT NULL, digest TEXT NOT NULL UNIQUE, revoked INTEGER NOT NULL DEFAULT 0);
CREATE TABLE IF NOT EXISTS document(
    version INTEGER PRIMARY KEY AUTOINCREMENT, data TEXT NOT NULL, at TEXT, actor TEXT);
CREATE TABLE IF NOT EXISTS packet(
    id TEXT PRIMARY KEY, booking TEXT NOT NULL, audience TEXT NOT NULL, data TEXT NOT NULL,
    at TEXT NOT NULL, current INTEGER NOT NULL);
CREATE UNIQUE INDEX IF NOT EXISTS published ON packet(booking,audience) WHERE current=1;
CREATE TABLE IF NOT EXISTS reply(
    id TEXT PRIMARY KEY, account TEXT NOT NULL, packet TEXT NOT NULL, at TEXT NOT NULL,
    data TEXT NOT NULL);
CREATE INDEX IF NOT EXISTS delivery ON reply(packet);
CREATE TABLE IF NOT EXISTS audit(at TEXT, actor TEXT, action TEXT, reference TEXT);
"""


class Problem(Exception):
    def __init__(self, message, status=422):
        super().__init__(message)
        self.status = status


def need(value, message, status=422):
    if not value:
        raise Problem(message, status)


def now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='seconds')


def uid():
    return secrets.token_hex(16)


def encode(data):
    return json.dumps(data, separators=(',', ':'), allow_nan=False, ensure_ascii=False)


def digest(key):
    return hashlib.sha256(key.encode()).hexdigest()


def text(s, size=240, empty=False):
    need(isinstance(s, str) and (empty or s.strip()) and len(s) <= size, "Check the text and its length.")
    return s


def photo(image):
    if image:
        text(image, 1850000)
        need(image.startswith('data:image/jpeg;base64,') and
             base64.b64decode(image.split(',', 1)[1], validate=True).startswith(b'\xff\xd8\xff'),
             'Choose a JPEG image under 1.3 MB.')


def grant(db, name, role, show='', days=90):
    need(role in ROLES and type(days) is int and 1 <= days <= 365, 'Choose a role and 1–365 days.')
    name = text(name, 24).strip()
    identity, key = uid(), secrets.token_urlsafe(32)
    db.execute('INSERT INTO account VALUES (?,?,?,?,?,?,0)',
               (identity, name, role, '' if role in DESK else text(show),
                int(time.time()) + days * 86400, digest(key)))
    return {'id': identity, 'key': key}


@contextlib.contextmanager
def connection(path):
    with contextlib.closing(sqlite3.connect(path, timeout=12, isolation_level=None)) as db:
        db.row_factory = sqlite3.Row
        yield db


def init(path, name):
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with connection(path) as db:
        db.execute("PRAGMA journal_mode=WAL")
        db.executescript(SCHEMA)
        with db:
            db.execute('BEGIN IMMEDIATE')
            need(not db.execute('SELECT 1 FROM account LIMIT 1').fetchone(), 'Already initialized.')
            result = grant(db, name, 'admin', days=365)
            db.execute("INSERT INTO audit VALUES (?,?,'init',?)", (now(), name, result['id']))
            return result['key']


def booking(data, key):
    show = next((s for s in data['shows'] if s['id'] == key), None)
    need(show, 'Booking missing. Refresh before continuing.', 404)
    return show


def latest(db):
    r = db.execute('SELECT data FROM document ORDER BY version DESC LIMIT 1').fetchone()
    need(r, 'No operations data yet. An administrator must seed this server first.', 404)
    return json.loads(r[0])


def validate(data):
    need(isinstance(data, dict), 'Expected an Operations document.')
    def rows(obj, field, key):
        values = obj.get(field)
        need(isinstance(values, list) and all(isinstance(v, dict) for v in values), 'Missing '+field)
        names = {text(v.get(key), 2000) for v in values}
        need(len(names) == len(values), 'Duplicate identifier in '+field)
        return names
    stock = rows(data, 'stock', 'key')
    rows(data, 'shows', 'id')
    for s in data['shows']:
        text(s['name'], 2048)
        rows(s, 'events', 'id')
        need(rows(s, 'items', 'key') <= stock, 'Unknown warehouse product.')
        for i in s['items']:
            need(all(type(i[k]) is int and i[k] >= 0 for k in ('qty', 'ordered')), 'Invalid quantity.')


def save(db, user, data):
    validate(data)
    raw = encode(data)
    need(len(raw.encode()) <= MAX_BODY - 8192, 'Operations data exceeds 96 MB.')
    version = db.execute('INSERT INTO document(data,at,actor) VALUES(?,?,?)',
                         (raw, now(), user['id'])).lastrowid
    db.execute('DELETE FROM document WHERE version <= ?', (version - 12,))
    return {'tag': str(version)}


def publish(db, user, p, data):
    s = booking(data, p['show'])
    channel, identity, stamp = p['audience'], uid(), now()
    if channel == 'field':
        details = p['details']
        need(details['id'] == s['id'] and details['version'] == 1, 'Wrong field guide.')
        info = {k: details[k] for k in ('show', 'venue', 'warehouse', 'events', 'tasks', 'trips', 'cables', 'units')}
        need(all(isinstance(info[k], list) for k in ('events','tasks','trips','cables','units')), 'Invalid guide.')
        result = {}
    else:
        client = db.execute("SELECT name FROM account WHERE id=? AND role='client' AND assignment=? "
                            "AND revoked=0 AND expires>?", (channel, s['id'], time.time())).fetchone()
        need(client, 'Choose an active client for this booking.')
        tier, index = p['tier'], p['tier']['index']
        proposal = s.get('proposal') or {}
        need(type(index) is int and 0 <= index < 3, 'Choose an estimate tier.')
        need(type(tier['amount']) in (int, float) and math.isfinite(tier['amount']) and tier['amount'] >= 0,
             'Check the proposal price.')
        lines = [{k: row[k] for k in ('name', 'detail', 'qty', 'price', 'option')}
                 for row in proposal['lines'] if row['tier'] in (-1, index)]
        need(lines and any(l['option'] != 'optional' for l in lines), 'Add a priced package.')
        expected = sum(round(i['qty'] * i['price'] + 1e-10, 2) for i in lines if i['option'] != 'optional')
        need(abs(tier['amount'] - expected) < 0.009, 'Quote total changed. Refresh and try again.')
        image = p.get('image', '')
        photo(image)
        info = {'show': s['name'], 'venue': s.get('venue', ''), 'client': proposal.get('client',''), 'amount': tier['amount'],
                'tier': proposal['tiers'][index], 'lines': lines, 'design': text(p['design'], 5000),
                'image': image, **{k: proposal.get(k, '') for k in ('company','ref','terms','expires')}}
        portal = s.setdefault('portal', {})
        # Superseded recipients immediately lose access to the previous quote.
        db.execute("UPDATE packet SET current=0 WHERE booking=? AND audience!='field'", (s['id'],))
        basis = {k:s.get(k) for k in ('name','venue','start','end','stamp','identity','proposal','clientId')}
        # Keep the comparison point from before the first approval. A remote
        # save may be followed by a desk reload before any local edit occurs.
        if not s.get('impact') and p.get('reference'):
            reference = p['reference']
            need(isinstance(reference, dict), 'Invalid analysis baseline.')
            for fact in reference.values():
                need(isinstance(fact,dict),'Invalid analysis baseline.')
                text(fact['rev'],80,True)
                text(fact['detail'],200,True)
            s['impact'] = {'version':1,'reference':reference,'history':[]}
        portal['quote'] = {'id':identity, 'tier':index, 'client':info['client'], 'recipient':client[0], 'stage':'Pending',
                           'amount':tier['amount'], 'at':stamp, 'basis':basis}
        result = save(db, user, data)
    db.execute('UPDATE packet SET current=0 WHERE booking=? AND audience=? AND current=1', (s['id'],channel))
    db.execute('INSERT INTO packet VALUES (?,?,?,?,?,1)', (identity,s['id'],channel,encode(info),stamp))
    return {**result, 'id':identity}


def own_packet(db, user, data):
    show = booking(data, user['assignment'])
    channel = 'field' if user['role'] in FIELD else user['id']
    r = db.execute('SELECT * FROM packet WHERE booking=? AND audience=? AND current=1',
                   (user['assignment'], channel)).fetchone()
    if not r:
        return None
    result = {'id':r['id'], 'at':r['at'], 'data':json.loads(r['data'])}
    if channel != 'field':
        q = show.get('portal',{}).get('quote',{})
        need(q.get('id') == r['id'], 'Request a new proposal.', 404)
        stale = any(show.get(k) != v for k,v in q['basis'].items())
        expires = result['data']['expires']
        expired = expires and expires < now()[:10]
        result.update(stage='Reissue needed' if stale or expired else q['stage'], note=q.get('note',''))
    else:
        if user['role']!='warehouse':
            result['data']['units']=[]
        reviews = {v['id']:v['action'] for v in show.get('portal',{}).get('reviews',[])}
        result['activity'] = [dict(id=x[0], at=x[1], status=reviews.get(x[0], 'Submitted')) for x in db.execute(
            'SELECT r.id,r.at FROM reply r JOIN packet p ON r.packet=p.id WHERE p.booking=? AND r.account=? '
            'ORDER BY r.rowid DESC LIMIT 25',(show['id'], user['id']))]
    return result


def field_event(user, data, p):
    # Reconstruct on the server from the published snapshot. Never accept a
    # replacement checklist, customer-supplied identity or private database.
    kind, key = p['kind'], p.get('item')
    note = text(p.get('note',''), 400, True)
    image = p.get('image','')
    photo(image)
    result = {'kind':kind, 'note':note, 'image':image}
    update = {'format':'planner-field-1', 'id':user['assignment'], 'initials':user['name'],
              'tasks':[], 'lines':[], 'units':[]}
    def find(name, attr='id'):
        item = next((v for v in data[name] if v[attr] == key), None)
        need(item, 'Check the published field guide.')
        return item
    if kind == 'note':
        need(note.strip() or image, 'Add a note or photo.')
        return {**result, 'summary':'Field note'}
    if kind == 'task':
        task = find('tasks')
        need(not task['done'], 'Task already complete.')
        update['tasks'].append({'id':key,'key':task['key']})
        result['summary'] = 'Completed • '+task['name']
    elif kind == 'line':
        line = find('cables','code')
        end, status = p.get('end',''), p.get('status')
        need(status in ('Pass','Fault') and end in ('',line['qrA'],line['qrB']), 'Check the cable end.')
        update['lines'].append({'code':key,'before':line.get('at',''),'status':status,'end':end,'notes':note})
        result['summary'] = status+' • '+line['id']
    else:
        need(kind=='unit' and user['role']=='warehouse','Warehouse access required.',403)
        unit = find('units')
        action = p['status']
        allowed = (['return'] if unit.get('seal') else ['return','damaged']) if unit['out'] else ['checkout']
        need(action in allowed, 'Invalid movement.')
        update['units'].append({'id':key,'code':unit['code'],'before':unit['before'],'action':action})
        result['summary'] = action+' • '+str(unit.get('barcode') or unit.get('name') or unit['code'])
    return {**result,'update':update}


def request(path, key, req):
    action = req['action']
    with connection(path) as db, db:
        db.execute('BEGIN' if action in ('load','poll','status','packet','image','login') else 'BEGIN IMMEDIATE')
        account = db.execute('SELECT id,name,role,assignment,expires FROM account WHERE digest=? '
                             'AND revoked=0 AND expires>?', (digest(key),time.time())).fetchone()
        need(account,'Access key expired, revoked or not recognized.',401)
        user = dict(account)
        role = user['role']
        tag = str(db.execute('SELECT coalesce(max(version),0) FROM document').fetchone()[0])
        if action=='login':
            return {'user':user,'tag':tag}
        if role not in DESK:
            need(action in ('packet','reply'), 'This account can only view its assigned publication.', 403)
            if action=='reply':
                identity = text(req['id'],80)
                previous = db.execute('SELECT account FROM reply WHERE id=?',(identity,)).fetchone()
                if previous:
                    need(previous[0] == user['id'], 'Duplicate report ID.',409)
                    return {'accepted':identity}
            data = latest(db)
            channel = own_packet(db, user, data)
            if action=='packet':
                return {'packet':channel}
            need(channel, 'The publication was withdrawn. Contact your lead.',409)
            prior = req['packet'] != channel['id']
            if role=='client':
                need(not prior, 'The proposal changed. Review the new copy.',409)
                need(channel['stage']=='Pending','This review is closed. Request a new proposal.',409)
                need(req['kind'] in ('Approved','Changes requested'), 'Check the requested action.')
                note = text(req.get('note',''),2000,req['kind']=='Approved')
                booking(data,user['assignment'])['portal']['quote'].update(stage=req['kind'],note=note,at=now())
                save(db,user,data)
                response = {'kind':'client', 'summary':req['kind'], 'note':note}
            else:
                if prior:
                    # Rebuild an offline report from its original immutable
                    # issue. The desk compares it to current records before
                    # accepting it. Withdrawn publications cannot be used.
                    original = db.execute("SELECT data FROM packet WHERE id=? AND booking=? "
                        "AND audience='field' AND current=0", (req['packet'],user['assignment'])).fetchone()
                    need(original, 'The publication changed. Contact your lead.',409)
                    channel = {'id':req['packet'], 'data':json.loads(original[0])}
                response = field_event(user,channel['data'],req)
                if prior:
                    response['summary']='Earlier guide • '+response['summary']
            db.execute('INSERT INTO reply VALUES (?,?,?,?,?)',(identity,user['id'],channel['id'],now(),encode(response)))
            result = {'accepted':identity}
        else:
            if action in ('grant','revoke','seed'):
                need(role=='admin', 'Administrator access required.',403)
            if action=='poll':
                return {'tag':tag}
            if action=='load':
                return {'tag':tag, 'db':latest(db)}
            if action in ('publish','save','seed','withdraw'):
                need(req.get('tag') == tag, 'The workspace changed. Refresh first.',409)
            if action in ('save','seed'):
                need((action=='seed')==(tag=='0'),'This server has already been initialized.',409)
                if action=='save':
                    old = {s['id']:s for s in latest(db)['shows']}
                    for s in req['db']['shows']:
                        # A normal save cannot forge a client decision.
                        need(s.get('portal',{}).get('quote') == old.get(s['id'],{}).get('portal',{}).get('quote'),
                             'Refresh the workspace before editing a proposal.',409)
                    for k in old.keys()-{x['id'] for x in req['db']['shows']}:
                        db.execute('UPDATE packet SET current=-1 WHERE booking=?',(k,))
                result = save(db,user,req['db'])
            elif action=='grant':
                if req['role'] not in DESK:
                    booking(latest(db),req['show'])
                result = grant(db,req['name'],req['role'],req.get('show'),req['days'])
            elif action=='revoke':
                need(req['id']!=user['id'],'Use another administrator to revoke this key.')
                need(db.execute('UPDATE account SET revoked=1 WHERE id=?',(req['id'],)).rowcount,'Missing account.')
                result = {}
            elif action=='publish':
                result = publish(db,user,req,latest(db))
            elif action=='withdraw':
                data = latest(db)
                s = booking(data,req['show'])
                db.execute('UPDATE packet SET current=-1 WHERE booking=?',(s['id'],))
                if s.get('portal',{}).get('quote'):
                    s['portal']['quote']['stage']='Withdrawn'
                result = save(db,user,data)
            elif action=='image':
                row = db.execute('SELECT data FROM reply WHERE id=?',(req['id'],)).fetchone()
                need(row,'Attachment missing.',404)
                return {'image':json.loads(row[0]).get('image','')}
            elif action=='status':
                k = req.get('show','')
                accounts = [dict(r) for r in db.execute(
                    'SELECT id,name,role,assignment,expires FROM account WHERE revoked=0 AND expires>? '
                    'AND (? OR assignment=?) ORDER BY name',(time.time(),role=='admin',k))]
                packets = [dict(r) for r in db.execute(
                    'SELECT id,audience,at FROM packet WHERE current=1 AND booking=?',(k,))]
                rows = []
                if k:
                    done = {r['id'] for r in booking(latest(db),k).get('portal',{}).get('reviews',[])}
                    for row in db.execute('SELECT r.*,a.name FROM reply r JOIN account a ON a.id=r.account '
                        'JOIN packet p ON p.id=r.packet WHERE p.booking=? ORDER BY r.rowid',(k,)):
                        if row['id'] in done:
                            continue
                        details = json.loads(row['data'])
                        rows.append(dict(details,id=row['id'],at=row['at'],author=row['name'],
                                         image=bool(details.get('image')),packet=row['packet']))
                        if len(rows)>=100:
                            break
                log = [dict(r) for r in db.execute('SELECT a.at,b.name,a.action,a.reference FROM audit a '
                    'LEFT JOIN account b ON a.actor=b.id ORDER BY a.rowid DESC LIMIT 40')] if role=='admin' else []
                return {'accounts':accounts,'packets':packets,'inbox':rows,'audit':log,'tag':tag}
            else:
                raise Problem('Unknown operation.',404)
        ref = result.get('id') or result.get('tag') or req.get('id') or req.get('show','')
        db.execute('INSERT INTO audit VALUES (?,?,?,?)',(now(),user['id'],action,str(ref)[:120]))
        return result


STATIC = {
    '/': ('portal.html', 'text/html'),
    '/portal.css': ('portal.css', 'text/css'),
    '/portal.js': ('portal.js', 'text/javascript'),
    '/jsQR.js': ('jsQR.js','text/javascript'),
    '/sw.js': ('sw.js', 'text/javascript')
}


class Handler(BaseHTTPRequestHandler):
    # Operations and access keys must never appear in the access log.
    def log_message(self, *args):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(30)

    def output(self, status, raw=b'', mime='application/json'):
        self.send_response(status)
        origin = self.headers.get('Origin','')
        if self.path == '/api' and re.fullmatch(r'http://127\.0\.0\.1:[0-9]{1,5}',origin):
            self.send_header('Access-Control-Allow-Origin',origin)
            self.send_header('Vary','Origin')
            self.send_header('Access-Control-Allow-Methods','POST')
            self.send_header('Access-Control-Allow-Headers','Authorization, Content-Type')
            self.send_header('Access-Control-Max-Age','600')
        self.send_header('Content-Security-Policy',
                         "default-src 'self'; style-src 'self'; connect-src 'self'; "
                         "img-src 'self' data: blob:; object-src 'none'; frame-ancestors 'none'; "
                         "base-uri 'none'; form-action 'none'")
        self.send_header('Referrer-Policy','no-referrer')
        self.send_header('Cache-Control','no-store' if self.path=='/api' else 'no-cache')
        self.send_header('X-Content-Type-Options','nosniff')
        self.send_header('Content-Type',mime+'; charset=utf-8')
        self.send_header('Content-Length',str(len(raw)))
        self.end_headers()
        if raw:
            self.wfile.write(raw)

    def do_GET(self):
        if self.path not in STATIC:
            return self.output(404)
        filename, mime = STATIC[self.path]
        source = ROOT/filename
        if filename=='jsQR.js' and not source.exists():
            source = ROOT.parent/'ShowPlanner'/'jsQR.js'
        self.output(200, source.read_bytes(), mime)

    def do_OPTIONS(self):
        self.output(204 if self.path=='/api' else 404)

    def do_POST(self):
        try:
            need(self.path=='/api','Unknown path.',404)
            auth = self.headers.get('Authorization','')
            need(re.fullmatch(r'Bearer [A-Za-z0-9_-]{43}', auth),'A valid key is required.',401)
            size = int(self.headers.get('Content-Length',0))
            need(self.headers.get_content_type()=='application/json' and not self.headers.get('Transfer-Encoding')
                 and 0 < size <= MAX_BODY, 'Send JSON under 96 MB.',413)
            raw = self.rfile.read(size)
            need(len(raw)==size, 'Incomplete request.')
            req = json.loads(raw)
            need(isinstance(req,dict), 'Expected a JSON object.')
            result = request(self.server.database, auth[7:], req)
            self.output(200, encode(result).encode())
        except Problem as error:
            self.output(error.status, encode({'error':str(error)}).encode())
        except (ValueError, TypeError, AttributeError, IndexError, KeyError, RecursionError, OverflowError):
            self.output(422,b'{"error":"Invalid request. Check the submitted records."}')
        except sqlite3.Error:
            self.output(503,b'{"error":"Database unavailable. Check disk space and try again."}')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('command', choices=('init','serve','backup','recover-admin'))
    ap.add_argument('--db',type=Path,default=DEFAULT)
    ap.add_argument('--name',default='Administrator')
    ap.add_argument('--out',type=Path)
    ap.add_argument('--bind',default='127.0.0.1')
    ap.add_argument('--port',type=int,default=8791)
    ap.add_argument('--cert')
    ap.add_argument('--key')
    args = ap.parse_args()
    if args.command in ('init','recover-admin'):
        if args.command=='init':
            key = init(args.db,args.name)
        else:
            need(args.db.is_file(),'Use init first.')
            with connection(args.db) as db, db:
                db.execute('BEGIN IMMEDIATE')
                recovery = grant(db, args.name, 'admin', days=365)
                db.execute("INSERT INTO audit VALUES (?,?,'recover-admin',?)",(now(),recovery['id'],recovery['id']))
                key = recovery['key']
        print('Store this administrator access key privately. It expires in 365 days.')
        print(key)
        return
    need(args.db.is_file(),'Use init first.')
    if args.command=='backup':
        need(args.out and not args.out.exists(),'Choose an unused --out database path.')
        with args.out.open('xb'):
            pass
        with connection(args.db) as source, connection(args.out) as dest:
            source.backup(dest)
        print('Database backup complete.')
        return
    need(bool(args.cert)==bool(args.key), 'Use both --cert and --key.')
    need(args.bind=='127.0.0.1' or args.cert,'A trusted HTTPS certificate and key are required off loopback.')
    with ThreadingHTTPServer((args.bind,args.port), Handler) as httpd:
        httpd.database = args.db
        if args.cert:
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.minimum_version = ssl.TLSVersion.TLSv1_2
            tls.load_cert_chain(args.cert,args.key)
            httpd.socket = tls.wrap_socket(httpd.socket,server_side=True)
        print('Planner server listening on', args.bind, httpd.server_port, 'HTTPS' if args.cert else 'HTTP (local only)')
        httpd.serve_forever()


if __name__=='__main__':
    try:
        main()
    except Problem as e:
        raise SystemExit(str(e)) from None
