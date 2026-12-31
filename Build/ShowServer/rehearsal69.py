"""Last-picture-only confidence returns. No disk recording and no per-watcher queue."""
import base64
import re
import secrets
import threading
import time
import live


class Returns:
    def __init__(self):
        self.lock = threading.Lock()
        self.rooms = {}

    def clear(self, show, epoch):
        with self.lock:
            self.rooms.pop((show, epoch), None)

    def request(self, db, user, req, check, text, desk, field):
        show, op = text(req.get('show'), 2000), req.get('op')
        check(db.execute('SELECT 1 FROM active_show WHERE id=?', (show,)).fetchone(), 'Booking unavailable.', 404)
        key = (show, live.generation(db, show))
        publish = user['role'] in desk
        if not publish:
            check(op == 'read' and user['role'] in field and user['assignment'] == show and
                  db.execute("SELECT 1 FROM packet WHERE booking=? AND current=1 AND audience='field'", (show,)).fetchone(),
                  'Join the published booking to receive its rehearsal.', 403)
            access = db.execute('SELECT names FROM channel_assignment WHERE booking=? AND account=?',
                                (show,user['id'])).fetchone()
            check(not access or access[0] != '[]', 'Crew access suspended.', 403)
        check(op in ('start','frame','read','stop'), 'Unknown rehearsal operation.')
        if op == 'frame':
            encoded = text(req.get('jpeg'), 700000)
            data = base64.b64decode(encoded, validate=True)
            check(100 < len(data) <= 524288 and data[:3] == b'\xff\xd8\xff' and data[-2:] == b'\xff\xd9',
                  'Expected a JPEG frame.')
            # Bound the decoded dimensions on the sender and receiver.
            at = 2
            while at + 9 < len(data) and data[at] == 255:
                kind = data[at+1]
                if kind in (192,193,194):
                    break
                if kind == 218:
                    at = len(data)
                    break
                at += 2 + int.from_bytes(data[at+2:at+4], 'big')
            check(at+9 < len(data) and data[at:at+2] in (b'\xff\xc0',b'\xff\xc1',b'\xff\xc2')
                  and data[at+5:at+9] == b'\x04\x38\x05\x00', 'Use the switcher 1280 by 1080 atlas.')
            grid = req.get('grid')
            check(type(grid) is int and grid in (2,3,4), 'Invalid grid.')
            frame = dict(jpeg=encoded, program=text(req.get('program',''),160,True),
                         preview=text(req.get('preview',''),160,True), grid=grid)
        with self.lock:
            now = time.monotonic()
            for expired in [key for key,r in self.rooms.items() if now-r['at']>6]:
                del self.rooms[expired]
            room = self.rooms.get(key)
            if op == 'read':
                if not room or not room['picture'] or now-room['at'] > 2.5:
                    return dict(live=False)
                if req.get('after') == room['stamp']:
                    return dict(live=True, stamp=room['stamp'])
                return dict(live=True, stamp=room['stamp'], **room['picture'])
            if op == 'start':
                check(not room, 'Another rehearsal is active. Stop it before linking this booking.', 409)
                check(len(self.rooms)<16, 'Too many active rehearsals.', 429)
                token = secrets.token_urlsafe(24)
                self.rooms[key] = dict(owner=user['id'],token=token,at=now,picture=None,stamp='')
                return dict(lease=token)
            check(room and room['owner']==user['id'] and room['token']==req.get('lease'),
                  'Rehearsal ended. Link this booking again.',409)
            if op == 'stop':
                del self.rooms[key]
            else:
                # A slow render or a stalled socket can bunch two successive captures.
                # Retain the last good image and the lease until the next display interval.
                if room['picture'] and now-room['at'] < .045:
                    return dict(ok=True, skipped=True)
                room.update(picture=frame, at=now, stamp=secrets.token_hex(10))
            return dict(ok=True)
