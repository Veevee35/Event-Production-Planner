"""Small Operations edits between exactly identified full SQLite revisions.

Every write still validates and stores a complete document. The bounded change
log only saves network traffic. A legacy save, a missing link or a long gap
falls back to the normal load path. Never apply an edit to a different base.
"""
import json
import secrets

SCHEMA = """
CREATE TABLE IF NOT EXISTS sync_revision(
    version INTEGER PRIMARY KEY, ticket TEXT NOT NULL UNIQUE, edits TEXT);
INSERT OR IGNORE INTO sync_revision(version,ticket)
    SELECT version, lower(hex(randomblob(16))) FROM document ORDER BY version DESC LIMIT 1;
"""

MAX_EDITS = 512
MAX_BYTES = 512 * 1024


def ticket(db, tag):
    row = db.execute('SELECT ticket FROM sync_revision WHERE version=?', (tag,)).fetchone()
    return row[0] if row else None


def poll(db, tag, req):
    result = {'tag': tag}
    if req.get('delta') == 1:
        result['ticket'] = ticket(db, tag)
    return result


def load(db, tag, req, latest):
    result = poll(db, tag, req)
    since = req.get('since')
    if result.get('ticket') and isinstance(since, str) and len(since) == 32:
        row = db.execute('SELECT version FROM sync_revision WHERE ticket=?', (since,)).fetchone()
        if row:
            cursor = row[0]
            groups = []
            size = 0
            for version, edits in db.execute(
                    'SELECT version,edits FROM sync_revision WHERE version>? ORDER BY version', (cursor,)):
                if version != cursor + 1 or not edits:
                    break
                size += len(edits.encode())
                if size > MAX_BYTES:
                    break
                groups.append(json.loads(edits))
                cursor = version
            if cursor == int(tag):
                return dict(result, since=since, groups=groups)
    return dict(result, db=latest(db))


def record(db, version, changes):
    token = secrets.token_hex(16)
    db.execute('INSERT INTO sync_revision VALUES (?,?,?)', (version, token, changes))
    # Leave room for several rounds of 15 desks even after the oldest full
    # document has been pruned. A ticket without edits starts a new chain.
    db.execute('DELETE FROM sync_revision WHERE version<=?', (version - 64,))
    return {'tag': str(version), 'ticket': token}


def apply(db, tag, req, before, need):
    if 'ticket' in req or 'changes' in req:
        need(req.get('ticket') and req['ticket'] == ticket(db, tag),
             'Workspace identity changed. Export your working copy and reload before continuing.', 412)
    if 'changes' not in req:
        return req['db'], None

    changes = req['changes']
    message = 'Invalid workspace edit. Export your working copy and reload.'
    need('db' not in req and isinstance(changes, list) and len(changes) <= MAX_EDITS, message)
    raw = json.dumps(changes, ensure_ascii=False, allow_nan=False, separators=(',', ':'))
    need(len(raw.encode()) <= MAX_BYTES, message)

    # Copy just the affected containers. The old document must remain pristine
    # for the normal proposal decision checks, including edits inside a quote.
    def replace(node, path, op):
        if not path:
            if len(op) == 2:
                return op[1]
            need(len(op) == 4 and isinstance(node, list), message)
            start, count, values = op[1:]
            need(type(start) is int and type(count) is int and isinstance(values, list)
                 and 0 <= start <= len(node) and 0 <= count <= len(node) - start, message)
            return node[:start] + values + node[start + count:]
        key = path[0]
        if isinstance(node, list):
            need(type(key) is int and 0 <= key < len(node), message)
        else:
            need(isinstance(node, dict) and isinstance(key, str)
                 and (key in node or len(path) == 1 and len(op) == 2), message)
        copy = node.copy()
        if len(path) == 1 and len(op) == 1:
            need(isinstance(node, dict), message)
            del copy[key]
        else:
            child = node[key] if isinstance(node, list) else node.get(key)
            copy[key] = replace(child, path[1:], op)
        return copy

    data = before
    for op in changes:
        need(isinstance(op, list) and len(op) in (1, 2, 4)
             and isinstance(op[0], list) and 1 <= len(op[0]) <= 64, message)
        data = replace(data, op[0], op)
    return data, raw
