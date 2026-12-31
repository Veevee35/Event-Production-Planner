"""Event Production Planner shared workspace and role-scoped field/client API."""
import argparse
import base64
import contextlib
import datetime
import hashlib
import json
from pathlib import Path
import re
import secrets
import sqlite3
import ssl
import threading
import time
import unicodedata
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import channels
import deltas
import cluster
import live
import hardware64
import studio
import resilience
import reliability65
import rehearsal69

ROOT = Path(__file__).resolve().parent
DEFAULT = Path.home() / "PlannerServer" / "operations.sqlite3"
DESK = {"admin", "planner"}
FIELD = {"technician", "warehouse"}
ROLES = DESK | FIELD | {"client"}
MAX_BODY = 96 * 1024 * 1024
ROOMS = channels.CHANNELS
HISTORY = 100
# SQLite serializes writes. Queue before opening a transaction instead of
# having a dozen contenders repeatedly sleep and try to upgrade a lock.
_writer = threading.Lock()
# Deliver channel plan changes in commit order without blocking voice or
# unrelated workspace writes while the relay refreshes its live subscriptions.
_plans = threading.Lock()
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
CREATE INDEX IF NOT EXISTS reports_by_account ON reply(account);
CREATE INDEX IF NOT EXISTS booking_packets ON packet(booking);
CREATE TABLE IF NOT EXISTS report_summary(id TEXT PRIMARY KEY, data TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS active_show(id TEXT PRIMARY KEY, reviews TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS channel_message(
    seq INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT NOT NULL, channel TEXT NOT NULL,
    user TEXT NOT NULL, id TEXT NOT NULL, text TEXT NOT NULL, at TEXT NOT NULL,
    UNIQUE(booking,channel,user,id));
CREATE INDEX IF NOT EXISTS channel_history ON channel_message(booking, channel, seq);
CREATE TABLE IF NOT EXISTS channel_plan(
    booking TEXT PRIMARY KEY, version INTEGER NOT NULL, names TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS channel_assignment(
    booking TEXT NOT NULL, account TEXT NOT NULL, names TEXT NOT NULL,
    PRIMARY KEY(booking,account));
CREATE TABLE IF NOT EXISTS direct_message(
    seq INTEGER PRIMARY KEY AUTOINCREMENT, booking TEXT NOT NULL,
    first_id TEXT NOT NULL, second_id TEXT NOT NULL, sender TEXT NOT NULL,
    id TEXT NOT NULL, text TEXT NOT NULL, at TEXT NOT NULL, seen INTEGER NOT NULL DEFAULT 0,
    CHECK(first_id < second_id AND sender IN (first_id,second_id)),
    UNIQUE(booking,first_id,second_id,sender,id));
CREATE INDEX IF NOT EXISTS direct_history ON direct_message(booking,first_id,second_id,seq);
CREATE INDEX IF NOT EXISTS direct_inbox ON direct_message(booking,second_id,first_id,seq);
CREATE TABLE IF NOT EXISTS channel_priority(
    booking TEXT NOT NULL, account TEXT NOT NULL, PRIMARY KEY(booking,account));
""" + reliability65.SCHEMA + channels.SCHEMA64 + deltas.SCHEMA + live.SCHEMA + studio.SCHEMA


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


def index_shows(db, data):
    # Channel access checks and report inboxes should never have to parse every
    # booking, equipment list and room snapshot on each refresh.
    db.execute('DELETE FROM active_show')
    db.executemany('INSERT INTO active_show VALUES (?,?)', (
        (s['id'], encode({r['id']:r.get('action','Reviewed') for r in s.get('portal',{}).get('reviews',[])}))
        for s in data['shows']))


def index_report(db, identity, report):
    # Never sort or deserialize a stack of JPEGs just to refresh an inbox.
    info = dict(report, image=bool(report.get('image')))
    db.execute('INSERT INTO report_summary VALUES (?,?)', (identity,encode(info)))


def upgrade(path):
    with connection(path) as db, db:
        db.execute('PRAGMA journal_mode=WAL')
        db.executescript(SCHEMA)
        db.execute('BEGIN IMMEDIATE')
        if db.execute('SELECT 1 FROM document LIMIT 1').fetchone():
            index_shows(db, latest(db))
        for row in db.execute('SELECT id,data FROM reply r WHERE NOT EXISTS '
                              '(SELECT 1 FROM report_summary s WHERE s.id=r.id)'):
            index_report(db, row[0], json.loads(row[1]))


def save(db, user, data, changes=None):
    validate(data)
    raw = encode(data)
    need(len(raw.encode()) <= MAX_BODY - 8192, 'Operations data exceeds 96 MB.')
    version = db.execute('INSERT INTO document(data,at,actor) VALUES(?,?,?)',
                         (raw, now(), user['id'])).lastrowid
    db.execute('DELETE FROM document WHERE version <= ?', (version - 12,))
    index_shows(db, data)
    return deltas.record(db,version,changes)


def quote_hundredths(value):
    """Match the planner's nonnegative two-decimal quantity and USD bounds."""
    need(type(value) in (int, float) and 0 <= value <= 100000000, 'Check the proposal quantity and price.')
    units = round(value * 100)
    need(abs(value - units / 100) < .000001, 'Use two decimal places for quantities and prices.')
    return units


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
        quoted = quote_hundredths(tier['amount'])
        lines = [{k: row[k] for k in ('name', 'detail', 'qty', 'price', 'option')}
                 for row in proposal['lines'] if row['tier'] in (-1, index)]
        need(lines and any(l['option'] != 'optional' for l in lines), 'Add a priced package.')
        # Same as business.js: integer hundredths times cents, half up per line.
        expected = 0
        for line in lines:
            qty, price = quote_hundredths(line['qty']), quote_hundredths(line['price'])
            need(qty > 0, 'Enter a positive package quantity.')
            if line['option'] != 'optional':
                expected += (qty * price + 50) // 100
        need(quoted == expected, 'Quote total changed. Refresh and try again.')
        amount = expected / 100
        image = p.get('image', '')
        photo(image)
        info = {'show': s['name'], 'venue': s.get('venue', ''), 'client': proposal.get('client',''), 'amount': amount,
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
                           'amount':amount, 'at':stamp, 'basis':basis}
        result = save(db, user, data)
    db.execute('UPDATE packet SET current=0 WHERE booking=? AND audience=? AND current=1', (s['id'],channel))
    db.execute('INSERT INTO packet VALUES (?,?,?,?,?,1)', (identity,s['id'],channel,encode(info),stamp))
    return {**result, 'id':identity}


def own_packet(db, user, data):
    channel = 'field' if user['role'] in FIELD else user['id']
    if channel == 'field':
        reviews = reviews_for(db, user['assignment'])
    else:
        show = booking(data,user['assignment'])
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
        result['activity'] = [dict(id=x[0], at=x[1], status=reviews.get(x[0], 'Submitted')) for x in db.execute(
            'SELECT r.id,r.at FROM reply r JOIN packet p ON r.packet=p.id WHERE p.booking=? AND r.account=? '
            'ORDER BY r.rowid DESC LIMIT 25',(user['assignment'], user['id']))]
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


def same_reply(saved, req):
    """Compare the submitted fields, ignoring network metrics and server-generated summaries."""
    if saved.get('note', '') != req.get('note', '') or saved.get('image', '') != req.get('image', ''):
        return False
    kind = saved['kind']
    if kind == 'client':
        return req.get('kind') == saved['summary']
    if kind != req.get('kind'):
        return False
    if kind == 'task':
        return req.get('item') == saved['update']['tasks'][0]['id']
    if kind == 'unit':
        item = saved['update']['units'][0]
        return (req.get('item'), req.get('status')) == (item['id'], item['action'])
    if kind == 'line':
        line = saved['update']['lines'][0]
        return (req.get('item'), req.get('status'), req.get('end', '')) == (line['code'], line['status'], line['end'])
    return kind == 'note'


def authenticated(db, key):
    row = db.execute('SELECT id,name,role,assignment,expires FROM account WHERE digest=? '
                     'AND revoked=0 AND expires>?', (digest(key),time.time())).fetchone()
    need(row,'Access key expired, revoked or not recognized.',401)
    return dict(row)


def reviews_for(db, show):
    row = db.execute('SELECT reviews FROM active_show WHERE id=?', (show,)).fetchone()
    need(row, 'Booking missing. Refresh before continuing.', 404)
    return json.loads(row[0])


def channel_plan(db, show):
    row = db.execute('SELECT version,names FROM channel_plan WHERE booking=?', (show,)).fetchone()
    # A missing plan means an existing six-channel show. An explicit empty
    # plan remains empty, including after a server restart.
    return (row[0], json.loads(row[1])) if row else (0, list(ROOMS))


def transaction(path, writing):
    return resilience.transaction(path, writing, _writer, connection, Problem)


def intercom(path, key, req):
    show = text(req.get('show'), 2000)
    op = req.get('op')
    need(op in (None, 'add', 'remove', 'assign', 'preset', 'station', 'handoff'), 'Unknown crew channel operation.')
    # An absent assignment follows the whole channel list. An explicit empty
    # assignment grants no chat or voice access. Bind assignments to key IDs,
    # never to display names (two operators can have the same name).
    with (_plans if op else contextlib.nullcontext()):
        with transaction(path, bool(op)) as db:
            user = authenticated(db, key)
            need(user['role'] in DESK, 'Only administrators and planners can manage crew channels.', 403)
            need(db.execute('SELECT 1 FROM active_show WHERE id=?', (show,)).fetchone(),
                 'Booking missing. Refresh before continuing.', 404)
            version, names = channel_plan(db, show)
            assigned = {k: json.loads(v) for k,v in db.execute(
                'SELECT account,names FROM channel_assignment WHERE booking=?', (show,))}
            crew = [dict(r) for r in db.execute(
                "SELECT id,name,role FROM account WHERE revoked=0 AND expires>? AND "
                "(role IN ('admin','planner') OR (role IN ('technician','warehouse') AND assignment=?)) "
                "ORDER BY name COLLATE NOCASE,id", (time.time(),show))]
            priority_ids = {row[0] for row in db.execute(
                'SELECT account FROM channel_priority WHERE booking=?', (show,))}
            denied = {row[0] for row in db.execute(
                'SELECT account FROM crew_whisper_denied WHERE booking=?', (show,))}
            if op:
                need(type(req.get('version')) is int and req['version']==version,
                     'Another planner changed the channels. Refresh and try again.', 409)
                if op == 'add':
                    name = unicodedata.normalize('NFKC', text(req.get('name'), 40)).strip()
                    need(name and len(name)<=40 and name.isprintable(), 'Use a visible name of 1 to 40 characters.')
                    name = ' '.join(name.split())
                    need(len(names)<32, 'A booking can have up to 32 channels.')
                    need(name.casefold() not in {s.casefold() for s in names}, 'That channel already exists.')
                    names.append(name)
                    ref = name
                elif op == 'remove':
                    ref = text(req.get('name'),40)
                    need(ref in names, 'Choose an existing channel.')
                    names.remove(ref)
                    channels.clear64(db,show,channel=ref)
                    db.execute('DELETE FROM channel_message WHERE booking=? AND channel=?', (show,ref))
                    for identity, selected in assigned.items():
                        if ref in selected:
                            selected.remove(ref)
                            db.execute('UPDATE channel_assignment SET names=? WHERE booking=? AND account=?',
                                       (encode(selected),show,identity))
                elif op in ('station','handoff'):
                    ref = channels.crew_change(db,req,show,crew,names,assigned,priority_ids,need)
                elif op == 'preset':
                    # Validate every membership before writing. Replacing settings in one
                    # transaction and one catalog event avoids exposing intermediate grants.
                    ref = text(req.get('name'),40)
                    channels.restore_plan(db, req, show, names, crew, assigned, priority_ids, need)
                else:
                    ref = text(req.get('id'),80)
                    need(any(a['id']==ref for a in crew), 'Choose a current crew account for this booking.')
                    need('channels' in req, 'Choose the assigned channels.')
                    if 'whisper' in req:
                        need(type(req['whisper']) is bool, 'Choose a valid Whisper setting.')
                        if req['whisper']:
                            denied.discard(ref)
                            db.execute('DELETE FROM crew_whisper_denied WHERE booking=? AND account=?', (show,ref))
                        else:
                            denied.add(ref)
                            db.execute('INSERT OR IGNORE INTO crew_whisper_denied VALUES (?,?)', (show,ref))
                    if 'priority' in req:
                        need(type(req['priority']) is bool, 'Choose a valid priority setting.')
                        if req['priority']:
                            priority_ids.add(ref)
                            db.execute('INSERT OR IGNORE INTO channel_priority VALUES (?,?)', (show,ref))
                        else:
                            priority_ids.discard(ref)
                            db.execute('DELETE FROM channel_priority WHERE booking=? AND account=?', (show,ref))
                    selected = req['channels']
                    if selected is None:
                        assigned.pop(ref, None)
                        db.execute('DELETE FROM channel_assignment WHERE booking=? AND account=?', (show,ref))
                    else:
                        need(isinstance(selected,list) and len(selected)<=len(names)
                             and all(isinstance(c,str) and c in names for c in selected)
                             and len(set(selected))==len(selected), 'Choose each available channel at most once.')
                        assigned[ref] = [c for c in names if c in selected]
                        db.execute('INSERT OR REPLACE INTO channel_assignment VALUES (?,?,?)',
                                   (show,ref,encode(assigned[ref])))
                version += 1
                db.execute('INSERT OR REPLACE INTO channel_plan VALUES (?,?,?)', (show,version,encode(names)))
                db.execute('INSERT INTO audit VALUES (?,?,?,?)',
                           (now(),user['id'],'intercom '+op,encode([show,ref])[:160]))
            posts = channels.stations(db,show) if req.get('detail64') else {}
            for account in crew:
                if req.get('detail64'):
                    account.update(station=posts.get(account['id'],''),brief=channels.shift(db,show,account['id'],False))
                identity = account['id']
                if account['role'] in DESK:
                    priority_ids.add(identity)
                account.update(channels=assigned.get(identity,names), automatic=identity not in assigned,
                               priority=identity in priority_ids, whisper=identity not in denied)
        if op:
            channels.configure(path, show, version, names, assigned, priority_ids,
                               req.get('target') if op=='handoff' else None, denied)
        return dict(version=version, channels=names, accounts=crew)


def direct_contacts(db, show, me, names, peer=None):
    """Same audience as the live roster, including eligible offline crew."""
    if not names:
        return []
    people = []
    query = """SELECT a.id,a.name,a.role,ca.names FROM account a
               LEFT JOIN channel_assignment ca ON ca.booking=? AND ca.account=a.id
               WHERE a.id<>? AND a.revoked=0 AND a.expires>? AND
               (a.role IN ('admin','planner') OR
                (a.role IN ('technician','warehouse') AND a.assignment=? AND EXISTS
                 (SELECT 1 FROM packet WHERE booking=? AND audience='field' AND current=1)))"""
    args = (show,me,time.time(),show,show)
    if peer is not None:
        query += ' AND a.id=?'
        args += (peer,)
    visible = set(names)
    for row in db.execute(query+' ORDER BY a.name COLLATE NOCASE,a.id',args):
        if row['names'] is not None and visible.isdisjoint(json.loads(row['names'])):
            continue
        people.append(dict(id=row['id'],name=row['name'],role=row['role']))
    return people


def direct_api(db, req, show, me, names):
    """Never use a supplied sender, pair ID, or channel name to address private data."""
    mode = req['mode']
    if mode == 'directory':
        people = direct_contacts(db,show,me,names)
        posts = channels.stations(db,show)
        for person in people:
            if person['id'] in posts:
                person['post'] = posts[person['id']]
        if people:
            stats = {row[0]: (row[1],row[2]) for row in db.execute("""
                SELECT CASE WHEN first_id=? THEN second_id ELSE first_id END AS other,
                       max(seq),sum(CASE WHEN sender<>? AND seen=0 THEN 1 ELSE 0 END)
                FROM direct_message WHERE booking=? AND (first_id=? OR second_id=?) GROUP BY other
                """,(me,me,show,me,me))}
            for person in people:
                person['last'],person['unread'] = stats.get(person['id'],(0,0))
        return dict(contacts=people)

    peer = text(req.get('peer'),80)
    if req.get('post'):
        need(channels.stations(db,show).get(peer)==req['post'],'The post changed. Choose the new operator.',409)
    need(direct_contacts(db,show,me,names,peer), 'That crew member is unavailable.', 403)
    pair = (show,*sorted((me,peer)))
    where = 'booking=? AND first_id=? AND second_id=?'
    query = ('SELECT m.seq,m.id,m.sender AS user,a.name AS author,m.at,m.text FROM direct_message m '
             'JOIN account a ON a.id=m.sender WHERE '+where)
    if mode == 'thread':
        rows = db.execute(query+' ORDER BY m.seq DESC LIMIT ?',(*pair,HISTORY))
        return dict(messages=[dict(row) for row in reversed(rows.fetchall())])
    if mode == 'read':
        seq = req.get('seq')
        need(type(seq) is int and 0 < seq < 2**63,'Invalid message number.')
        # A read only covers messages already in this pair's thread. A newer
        # arrival between loading the thread and reading it must stay unread.
        db.execute('UPDATE direct_message SET seen=1 WHERE '+where+
                   ' AND sender=? AND seen=0 AND seq<=? AND EXISTS '
                   '(SELECT 1 FROM direct_message WHERE '+where+' AND seq=?)',
                   (*pair,peer,seq,*pair,seq))
        return {}

    identity = text(req.get('id'),80)
    message = text(req.get('text'),1000).strip()
    reference = (*pair,me,identity)
    prior = db.execute(query+' AND m.sender=? AND m.id=?',reference).fetchone()
    if prior:
        need(prior['text']==message,'This message ID has already been used.',409)
        return dict(message=dict(prior),duplicate=True)
    seq = db.execute('INSERT INTO direct_message(booking,first_id,second_id,sender,id,text,at) '
                     'VALUES(?,?,?,?,?,?,?)',(*reference,message,now())).lastrowid
    db.execute('DELETE FROM direct_message WHERE '+where+' AND seq <= '
               '(SELECT seq FROM direct_message WHERE '+where+' ORDER BY seq DESC LIMIT 1 OFFSET ?)',
               (*pair,*pair,HISTORY))
    return dict(message=dict(db.execute(query+' AND m.seq=?',(*pair,seq)).fetchone()))


def channel_api(path, key, req):
    """Called only by authenticated WebSocket handling, never exposed as an HTTP action."""
    show, channel, mode = text(req['show'],2000), req.get('channel'), req['mode']
    private = mode in ('directory','thread','direct','read')
    need(private or mode in ('check','join','send','notice64'), 'Choose a crew channel.')
    writing = mode in ('send','direct','read') or (mode=='notice64' and req.get('operation')!='list')
    with transaction(path, writing) as db:
        user = authenticated(db, key)
        allowed = user['role'] in DESK or (
            user['role'] in FIELD and user['assignment']==show and
            db.execute("SELECT 1 FROM packet WHERE booking=? AND current=1 AND audience='field'", (show,)).fetchone())
        need(allowed and db.execute('SELECT 1 FROM active_show WHERE id=?', (show,)).fetchone(),
             'Crew access to this booking is unavailable.', 403)
        version, names = channel_plan(db, show)
        assignment = db.execute('SELECT names FROM channel_assignment WHERE booking=? AND account=?',
                                (show,user['id'])).fetchone()
        if assignment:
            names = json.loads(assignment[0])
        if mode=='notice64':
            need(req.get('version')==version,'Refresh your assignments.',409)
            change = channels.notice64(db,req,user,show,names,need,now)
            if req.get('operation')=='list':
                change.update(channels.board64(db,user,show,names,direct_contacts))
            return change
        if (mode == 'send' or private) and 'version' in req:
            need(req['version']==version, 'The channel list changed. Check your destination and resend.', 409)
        if private:
            return direct_api(db,req,show,user['id'],names)
        if mode == 'join' and channel is None:
            channel = names[0] if names else None
        elif mode != 'check':
            need(channel in names, 'This channel is unavailable.', 403)
        result = dict(user=user,channels=names,version=version,channel=channel)
        if mode in ('join', 'check'):
            result['whisper'] = not db.execute(
                'SELECT 1 FROM crew_whisper_denied WHERE booking=? AND account=?',(show,user['id'])).fetchone()
            result['priority'] = user['role'] in DESK or bool(db.execute(
                'SELECT 1 FROM channel_priority WHERE booking=? AND account=?',(show,user['id'])).fetchone())
        query = ('SELECT m.seq,m.id,m.user,a.name AS author,m.at,m.text FROM channel_message m '
                 'JOIN account a ON a.id=m.user WHERE m.booking=? AND m.channel=? ')
        if mode=='join':
            rows = db.execute(query+'ORDER BY m.seq DESC LIMIT ?', (show,channel,HISTORY))
            result['messages'] = list(reversed([dict(row) for row in rows]))
        elif mode=='send':
            identity = text(req['id'],80)
            message = text(req['text'],1000).strip()
            info = (show,channel,user['id'],identity)
            row = db.execute(query+'AND m.user=? AND m.id=?', info).fetchone()
            if row:
                need(row['text']==message, 'This message ID has already been used.',409)
                result.update(duplicate=True, message=dict(row))
            else:
                stamp = now()
                seq = db.execute('INSERT INTO channel_message(booking,channel,user,id,text,at) '
                                 'VALUES(?,?,?,?,?,?)', (*info,message,stamp)).lastrowid
                db.execute('DELETE FROM channel_message WHERE booking=? AND channel=? AND seq <= '
                           '(SELECT seq FROM channel_message WHERE booking=? AND channel=? '
                           'ORDER BY seq DESC LIMIT 1 OFFSET ?)', (show,channel,show,channel,HISTORY))
                result['message'] = dict(seq=seq, id=identity, author=user['name'], user=user['id'],
                                         at=stamp, text=message)
        return result


import companion63


def request(path, key, req):
    action = req['action']
    if action == 'intercom':
        return intercom(path, key, req)
    deleted = {}
    reading = action in ('load','poll','status','packet','image','login','health','station','companion','network65','gateway65') or (
        action == 'live' and live.reading(req)) or (action=='studio' and req.get('op') in studio.READ)
    with transaction(path, not reading) as db:
        user = authenticated(db,key)
        role = user['role']
        host = resilience.host(path)
        if host:
            host.person(user,req)
            companion63.observe(host,user,req)
        recorder=getattr(host,'recorder',None)
        if action in ('network65','gateway65'):
            need(recorder,'Start the production server.',503)
            if action=='gateway65':
                return dict(scope=host.replica.cluster if host.replica else recorder.identity,user=user['id'],
                            gateways=recorder.gateways)
            return recorder.command(user,req,need,db)
        if action=='station':
            need(role!='client','Crew only.',403)
            rev=db.execute('SELECT coalesce(max(version),0) FROM document').fetchone()[0]
            return dict(ok=True,**(recorder.heartbeat(user,req,rev) if recorder else {}))
        if action=='companion':
            need(role in DESK,'Planner access required.',403)
            return companion63.view(db,latest(db),req.get('show'),str(db.execute('SELECT max(version) FROM document').fetchone()[0]),need)
        if action=='studio':
            return studio.request(db,user,req,(need,text,encode,now))
        if action=='live':
            if req.get('op') in ('move','claim'):
                need(not studio.locked(db,req.get('show')),'Show locked by an administrator.',423)
            req.pop('_notes',None)
            result=live.request(db,user,req,need)
            if recorder:
                recorder.live(user,req,db)
            return result
        if action=='health':
            need(role=='admin','Administrator access required.',403)
            need(host,'Start the production server to monitor its health.',503)
            return host.snapshot(db,channels.metrics(path))
        tag = str(db.execute('SELECT coalesce(max(version),0) FROM document').fetchone()[0])
        if action=='login':
            return {'user':user,'tag':tag}
        if role not in DESK:
            need(action in ('packet','reply'), 'This account can only view its assigned publication.', 403)
            if action=='reply':
                identity = text(req['id'],80)
                previous = db.execute('SELECT account,packet,data FROM reply WHERE id=?',(identity,)).fetchone()
                if previous:
                    need(previous['account'] == user['id'] and previous['packet'] == req.get('packet')
                         and same_reply(json.loads(previous['data']), req),
                         'This receipt already belongs to a different report. Review the unsent copy.', 409)
                    return {'accepted':identity}
            data = latest(db) if role=='client' else None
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
            index_report(db,identity,response)
            result = {'accepted':identity}
        else:
            if action in ('grant','revoke','seed'):
                need(role=='admin', 'Administrator access required.',403)
            if action=='poll':
                return deltas.poll(db,tag,req)
            if action=='load':
                return deltas.load(db,tag,req,latest)
            if action in ('publish','save','seed','withdraw'):
                need(req.get('tag') == tag, 'The workspace changed. Refresh first.',409)
            if action in ('save','seed'):
                need((action=='seed')==(tag=='0'),'This server has already been initialized.',409)
                data, changes = req.get('db'), None
                if action=='save':
                    before = latest(db)
                    old = {s['id']:s for s in before['shows']}
                    data, changes = deltas.apply(db,tag,req,before,need)
                    for s in data['shows']:
                        # A normal save cannot forge a client decision.
                        need(s.get('portal',{}).get('quote') == old.get(s['id'],{}).get('portal',{}).get('quote'),
                             'Refresh the workspace before editing a proposal.',409)
                    studio.protect(db,old,data,need)
                    for k in old.keys()-{x['id'] for x in data['shows']}:
                        db.execute('UPDATE packet SET current=-1 WHERE booking=?',(k,))
                        deleted[k] = live.delete(db,k)
                        channels.clear64(db,k)
                        studio.remove(db,k)
                        db.execute('DELETE FROM channel_priority WHERE booking=?',(k,))
                        db.execute('DELETE FROM channel_message WHERE booking=?',(k,))
                        db.execute('DELETE FROM direct_message WHERE booking=?',(k,))
                        db.execute('DELETE FROM channel_assignment WHERE booking=?',(k,))
                        db.execute('DELETE FROM channel_plan WHERE booking=?',(k,))
                result = save(db,user,data,changes)
                if action=='save':
                    live.schedule(db,before,data,user)
            elif action=='grant':
                if req['role'] not in DESK:
                    booking(latest(db),req['show'])
                result = grant(db,req['name'],req['role'],req.get('show'),req['days'])
            elif action=='revoke':
                need(req['id']!=user['id'],'Use another administrator to revoke this key.')
                need(db.execute('UPDATE account SET revoked=1 WHERE id=?',(req['id'],)).rowcount,'Missing account.')
                channels.clear64(db,account=req['id'])
                db.execute('DELETE FROM channel_assignment WHERE account=?',(req['id'],))
                db.execute('DELETE FROM channel_priority WHERE account=?',(req['id'],))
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
                    done = reviews_for(db,k)
                    for row in db.execute('SELECT r.id,r.at,r.packet,s.data,a.name FROM reply r '
                        'JOIN report_summary s ON s.id=r.id JOIN account a ON a.id=r.account '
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
    # Invalidate only once durable. WebSocket dispatch never waits on a lock
    # while the HTTP writer holds the database transaction.
    if recorder and action in ('grant','revoke','publish','withdraw','save','seed'):
        recorder.note(user,'Operator',action,'R'+str(result.get('tag','')) if action=='save' else '',2 if action=='save' else 0)
    if action=='revoke':
        channels.invalidate(path,account=req['id'])
    elif action=='withdraw':
        channels.invalidate(path,show=req['show'],field=True)
    elif action=='grant' and req['role']!='client':
        channels.contacts_changed(path,show=req['show'] if req['role'] in FIELD else None)
    elif action=='publish' and req['audience']=='field':
        channels.contacts_changed(path,show=req['show'])
    for k, epoch in deleted.items():
        hardware64.clear(path, k, epoch)
        if getattr(host, 'returns', None):
            host.returns.clear(k, epoch)
        channels.invalidate(path,show=k)
    return result


STATIC = {
    '/': ('portal.html', 'text/html'),
    '/portal.css': ('portal.css', 'text/css'),
    '/sheets62.js': ('sheets62.js', 'text/javascript'),
    '/stations63.js': ('stations63.js', 'text/javascript'),
    '/companion63.js': ('companion63.js', 'text/javascript'),
    '/portal.js': ('portal.js', 'text/javascript'),
    '/channels.js': ('channels.js', 'text/javascript'),
    '/channel-audio.js': ('channel-audio.js', 'text/javascript'),
    '/channels.css': ('channels.css', 'text/css'),
    '/jsQR.js': ('jsQR.js','text/javascript'),
    '/sw.js': ('sw.js', 'text/javascript'),
    '/hardware64.js': ('hardware64.js','text/javascript'),
    '/hardware64.css': ('hardware64.css','text/css'),
    '/live-ui.js': ('live-ui.js','text/javascript'),
    '/live-ui.css': ('live-ui.css','text/css'),
    '/beltpack.html': ('beltpack.html','text/html'),
    '/beltpack.js': ('beltpack.js','text/javascript')
}


class MediaLane:
    # Space media chunks outside SQLite and the voice relay. Foreground
    # requests never wait on this lane. One chunk per client is in flight.
    def __init__(self):
        self.lock=threading.Lock()
        self.next_slot=0
        self.priority_until=0
        self.paced=0

    def reserve(self,req,voice,now):
        with self.lock:
            if req.get('action')=='live' and req.get('op') in ('call','clock','caller64'):
                self.priority_until=now+1
                return 0
            if req.get('action')!='studio' or req.get('op') not in ('upload','download'):
                return 0
            if not voice.get('connected') and now>=self.priority_until:
                return 0
            interval=.22 if voice.get('queued',0)>2 or now<self.priority_until else .08
            self.next_slot=min(now+4,max(self.next_slot,now)+interval)
            self.paced+=1
            return self.next_slot-now


class ProductionServer(ThreadingHTTPServer):
    # A whole crew may reconnect together after a switch or AP restarts.
    request_queue_size = 256
    channel_api = staticmethod(channel_api)

    def __init__(self, *args, **kwargs):
        self.returns = rehearsal69.Returns()
        self.lane = MediaLane()
        self.slots = threading.BoundedSemaphore(256)
        self.monitor = None
        super().__init__(*args, **kwargs)

    @property
    def database(self):
        return self.monitor.path

    @database.setter
    def database(self,path):
        if self.monitor:
            self.monitor.recorder.close()
            self.monitor.close()
        self.monitor = resilience.Monitor(path)
        self.monitor.returns = self.returns
        self.monitor.recorder = reliability65.Recorder(self.monitor.path,transaction)

    def server_close(self):
        super().server_close()
        if self.monitor:
            self.monitor.recorder.close()
            self.monitor.close()

    def process_request(self, sock, client):
        if not self.slots.acquire(False):
            self.shutdown_request(sock)
            return
        try:
            super().process_request(sock,client)
        except Exception:
            self.slots.release()
            raise

    def process_request_thread(self, sock, client):
        try:
            super().process_request_thread(sock,client)
        finally:
            self.slots.release()


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    disable_nagle_algorithm = True
    # Operations and access keys must never appear in the access log.
    def log_message(self, *args):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(30)

    def handle(self):
        try:
            super().handle()
        except (ConnectionError, TimeoutError, ssl.SSLError):
            # Idle TLS sessions and devices changing networks may close mid-request.
            self.close_connection = True

    def meter(self, incoming, outgoing):
        if getattr(self.server, "monitor", None):
            self.server.monitor.meter(incoming,outgoing)

    def available(self):
        replica = getattr(getattr(self.server,"monitor",None),"replica",None)
        if replica and not replica.ready():
            self.close_connection = True
            self.output(503,b'{"error":"Server switching. Retry in a few seconds."}')
            return False
        return True

    def output(self, status, raw=b'', mime='application/json'):
        self.meter(0,len(raw))
        self.send_response(status)
        if status == 503:
            self.send_header('Retry-After', '1')
            if self.close_connection:
                self.send_header('Connection', 'close')
        origin = self.headers.get('Origin','')
        gateways=getattr(getattr(getattr(self.server,'monitor',None),'recorder',None),'gateways',[])
        if self.path == '/api' and (origin in gateways or re.fullmatch(r'http://127\.0\.0\.1:[0-9]{1,5}',origin)):
            self.send_header('Access-Control-Allow-Origin',origin)
            self.send_header('Vary','Origin')
            self.send_header('Access-Control-Allow-Methods','POST')
            self.send_header('Access-Control-Allow-Headers','Authorization, Content-Type')
            self.send_header('Access-Control-Max-Age','600')
        host = self.headers.get('Host','')
        ws = 'wss://' if isinstance(self.connection, ssl.SSLSocket) else 'ws://'
        endpoint = ws+host if re.fullmatch(r'[A-Za-z0-9.-]+(?::[0-9]{1,5})?',host) else ''
        peers=' '.join(g+' '+g.replace('http','ws',1) for g in gateways)
        self.send_header('Content-Security-Policy',
                         f"default-src 'self'; style-src 'self'; connect-src 'self' {endpoint} {peers}; "
                         "img-src 'self' data: blob:; media-src 'self' blob:; object-src 'none'; frame-ancestors 'none'; "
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
        if not self.available():
            return
        if self.path=='/channels':
            self.close_connection = True
            return channels.handle(self)
        if self.path not in STATIC:
            return self.output(404)
        filename, mime = STATIC[self.path]
        source = ROOT/filename
        if not source.exists():
            source = ROOT.parent/'ShowPlanner'/filename
        self.output(200, source.read_bytes(), mime)

    def do_OPTIONS(self):
        self.output(204 if self.path=='/api' else 404)

    def do_POST(self):
        # Don't reuse connections on which the body was rejected before reading.
        reuse = not self.close_connection
        self.close_connection = True
        try:
            need(self.path=='/api','Unknown path.',404)
            auth = self.headers.get('Authorization','')
            need(re.fullmatch(r'Bearer [A-Za-z0-9_-]{43}', auth),'A valid key is required.',401)
            size = int(self.headers.get('Content-Length',0))
            need(len(self.headers.get_all('Content-Length',[]))==1 and
                 self.headers.get_content_type()=='application/json' and not self.headers.get('Transfer-Encoding')
                 and 0 < size <= MAX_BODY, 'Send JSON under 96 MB.',413)
            raw = self.rfile.read(size)
            need(len(raw)==size, 'Incomplete request.')
            # A close with unread request bytes can turn a standby's valid
            # 503 into a TCP reset on Windows. Drain the bounded body first.
            if not self.available():
                return
            self.close_connection = not reuse
            req = json.loads(raw)
            need(isinstance(req,dict), 'Expected a JSON object.')
            self.meter(len(raw),0)
            if req.get('action')=='studio' and req.get('op') in ('upload','download'):
                delay=self.server.lane.reserve(req,channels.metrics(self.server.database),time.monotonic())
                if delay>0:
                    time.sleep(delay)
            with (self.server.monitor.timed('http') if getattr(self.server,'monitor',None) else contextlib.nullcontext()):
                if req.get('action')=='rehearsal69':
                    with transaction(self.server.database, False) as db:
                        actor=authenticated(db,auth[7:])
                        result=self.server.returns.request(db,actor,req,need,text,DESK,FIELD)
                elif req.get('action')=='crewHost69':
                    desk=getattr(self.server,'crew_desk',None)
                    need(desk,'Available only inside Event Production Planner.',403)
                    result=desk.run(auth[7:],req,self.client_address[0])
                else:
                    result = request(self.server.database, auth[7:], req)
            if req.get('action')=='live':
                self.server.lane.reserve(req,{},time.monotonic())
            if req.get('action')=='health':
                result['pacedMedia']=self.server.lane.paced
            if req.get('action')=='login':
                routes=self.server.monitor.recorder.gateways
                if routes:
                    result['gateways65']=routes
            self.output(200, encode(result).encode())
        except Problem as error:
            self.output(error.status, encode({'error':str(error)}).encode())
        except (ValueError, TypeError, AttributeError, IndexError, KeyError, RecursionError, OverflowError):
            self.output(422,b'{"error":"Invalid request. Check the submitted records."}')
        except sqlite3.Error:
            self.output(503,b'{"error":"Database unavailable. Check disk space and try again."}')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('command', choices=('init','serve','backup','recover-admin','pair','witness'))
    ap.add_argument('--db',type=Path,default=DEFAULT)
    ap.add_argument('--name',default='Administrator')
    ap.add_argument('--out',type=Path)
    ap.add_argument('--bind',default='127.0.0.1')
    ap.add_argument('--port',type=int,default=8791)
    ap.add_argument('--cert')
    ap.add_argument('--key')
    ap.add_argument('--node-a',help='First worker host:port for the witness gateway.')
    ap.add_argument('--node-b',help='Second worker host:port for the witness gateway.')
    ap.add_argument('--node',choices=('a','b'),help='Local worker on a clustered server.')
    ap.add_argument('--token-file',type=Path,help='Private shared worker credential file.')
    ap.add_argument('--witness',help='HTTPS origin for the worker control connection.')
    ap.add_argument('--ca',help='Additional trusted witness CA certificate.')
    ap.add_argument('--gateway-token',type=Path,help='Separate read-only route key for a second gateway.')
    ap.add_argument('--public-port',type=int,default=8791,help='Witness front end for crew and desks.')
    ap.add_argument('--gateway-origin', action='append', default=[], type=reliability65.origin,
                    help='Exact trusted gateway origin. Specify twice to pair only these two listeners.')
    ap.add_argument('--probe-port',type=int,help='Optional UDP echo port on a standalone host.')
    args = ap.parse_args()
    if args.command=='pair':
        need(args.token_file, 'Choose an unused --token-file path.')
        import os
        with os.fdopen(os.open(args.token_file,os.O_CREAT|os.O_WRONLY|os.O_EXCL,0o600),'w') as target:
            target.write(secrets.token_urlsafe(32))
        print('Worker credential created. Copy privately to each worker.')
        return
    if args.command=='backup':
        return run(args)
    with cluster.service_lock(args.db):
        return run(args)


def run(args):
    role=None
    if args.db.is_file():
        with connection(args.db) as db:
            meta=cluster.identity(db)
            role=meta[2] if meta else None
    if role:
        need(args.command=='backup' or (args.command=='witness' and role=='witness')
             or (args.command=='serve' and args.node and role=='worker-'+args.node and args.witness),
             'This is a cluster database. Start its matching server role, or back up to a fresh database.')
    need(not (args.node or args.witness) or args.command=='serve' and args.node and args.witness,
         'Use serve with both --node and --witness.')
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
    need(args.db.is_file() or args.witness,'Initialize the standalone database or witness first.')
    if args.command=='backup':
        need(args.out and not args.out.exists(),'Choose an unused --out database path.')
        with args.out.open('xb'):
            pass
        with connection(args.db) as source, connection(args.out) as dest:
            source.backup(dest)
            # A named backup is a separate, offline recovery point.
            if role:
                dest.executescript('DROP TABLE epp_log; DROP TABLE epp_cluster;')
        print('Database backup complete.')
        return
    need(bool(args.cert)==bool(args.key), 'Use both --cert and --key.')
    need(args.bind=='127.0.0.1' or args.cert,'A trusted HTTPS certificate and key are required off loopback.')
    replica=None
    if args.witness:
        need(args.node and args.token_file, 'Supply --node and --token-file.')
        replica=cluster.Replica(args.db,args.node,args.witness,cluster.secret_file(args.token_file),_writer,args.ca)
    else:
        upgrade(args.db)
        if args.command=='witness':
            need(args.port!=args.public_port,'Use separate worker control and public ports.')
            return cluster.witness_server(args)
    # Keep WAL open between bursts so the last request doesn't repeatedly pay
    # for a checkpoint and file teardown. This handle never holds a transaction.
    with connection(args.db) as anchor, ProductionServer((args.bind,args.port), Handler) as httpd:
        anchor.execute('SELECT 1 FROM account LIMIT 1').fetchone()
        httpd.database = args.db
        origins=list(dict.fromkeys(getattr(args,'gateway_origin',[])))
        if origins:
            need(len(origins)==2 and all(o.startswith('https://') or args.bind=='127.0.0.1' for o in origins),
                 'Provide two different trusted HTTPS gateway origins.')
            httpd.monitor.recorder.gateways=origins
        port=getattr(args,'probe_port',None)
        if port is not None:
            need(not replica and 1<=port<=65535,'Use a dedicated UDP port on a standalone host.')
            httpd.monitor.recorder.listen(args.bind,port)
        if args.cert:
            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.minimum_version = ssl.TLSVersion.TLSv1_2
            tls.load_cert_chain(args.cert,args.key)
            # Defer each TLS handshake to the worker with the socket timeout.
            httpd.socket = tls.wrap_socket(httpd.socket,server_side=True,do_handshake_on_connect=False)
        if replica:
            httpd.monitor.replica=replica
            replica.thread.start()
        print('Planner server listening on', args.bind, httpd.server_port, 'HTTPS' if args.cert else 'HTTP (local only)', flush=True)
        try:
            httpd.serve_forever()
        finally:
            if replica:
                replica.close()


if __name__=='__main__':
    try:
        main()
    except (Problem, OSError, ValueError, sqlite3.Error) as e:
        raise SystemExit(str(e)) from None
