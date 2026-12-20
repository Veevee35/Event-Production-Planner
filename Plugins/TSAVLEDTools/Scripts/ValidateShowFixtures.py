"""Check fixture pack integrity, original ZIP coverage and rendered layout.

Run from the project root:
    python Plugins/TSAVLEDTools/Scripts/ValidateShowFixtures.py

To also check an Unreal fixture gallery pass, add
    --gallery Saved/NativePackageReview/<run>/Saved/FixtureReview
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import csv
import json
from pathlib import Path
from zipfile import ZipFile
from zlib import crc32
import numpy as np
from BuildShowFixtures import ROOT, validate


def check_source(file):
    data = file.read_bytes()
    with ZipFile(file) as z:
        error = z.testzip()
        if error:
            raise ValueError(f'{file.name} has a damaged {error}')
    return len(data), crc32(data)


def sources(directory, profiles):
    files = list(directory.rglob('*.gdtf'))
    names = Counter(file.name for file in files)
    if not files or Counter(row['source'] for row in profiles) != names:
        raise ValueError('Manifest does not match extracted profiles')
    archives = sorted(directory.glob('*.zip'))
    originals = Counter()
    for file in archives:
        with ZipFile(file) as z:
            for member in z.infolist():
                if member.filename.lower().endswith('.gdtf'):
                    originals[member.file_size, member.CRC] += 1
    with ThreadPoolExecutor(6) as threads:
        checked = Counter(threads.map(check_source, files))
    if archives and checked != originals:
        raise ValueError('Extracted GDTFs differ from original archive contents')
    print(f'Pass: {len(archives)} ZIPs, {len(files)} GDTFs, {len(checked)} distinct payloads')


def geometry(data, profile, fraction=None):
    pan = np.array(profile['pan'])
    tilt = pan + profile['tilt']
    # Match the fixture's pan-then-tilt transform. Test joint limits as
    # well as the zero pose, since a detached lens can look fine at rest.
    p = 0. if fraction is None else np.deg2rad(profile['panMin']*(1-fraction)+profile['panMax']*fraction)
    t = 0. if fraction is None else np.deg2rad(profile['tiltMin']*(1-fraction)+profile['tiltMax']*fraction)
    cp, sp, ct, st = np.cos(p), np.sin(p), np.cos(t), np.sin(t)
    pm = np.array([[cp, -sp, 0], [sp, cp, 0], [0, 0, 1]])
    tm = np.array([[1, 0, 0], [0, ct, -st], [0, st, ct]])
    pitch, yaw, _ = np.deg2rad(profile['beam'])
    if abs(np.cos(pitch)*np.cos(yaw)) > .999:
        tm = np.array([[ct, 0, -st], [0, 1, 0], [st, 0, ct]])

    def move(points, role):
        if role in ('head', 'lens'):
            points = points @ tm.T + tilt - pan
        if role != 'base':
            points = points @ pm.T + pan
        return points

    bounds = {}
    for part in profile['parts']:
        role = part['role']
        pos = np.frombuffer(data, '<f4', count=part['vertices']*6,
                            offset=part['offset']).reshape(-1, 6)[:, :3]
        pos = move(pos, role)
        if role in bounds or not np.isfinite(pos).all():
            raise ValueError('Invalid part origin or duplicate role')
        bounds[role] = (pos.min(0), pos.max(0))
    low = np.min([a for a, b in bounds.values()], axis=0)
    high = np.max([b for a, b in bounds.values()], axis=0)
    scale = np.max(high-low)
    if not 2 <= scale <= 500:
        raise ValueError('Review overall size')
    # Match the native audit. Every role must be reachable from every
    # other role through touching or nearly touching component bounds.
    connected = {next(iter(bounds))}
    for _ in bounds:
        for name in list(connected):
            a, b = bounds[name]
            for other, (u, v) in bounds.items():
                if max(np.maximum(a-v, u-b)) <= max(5, .1*scale):
                    connected.add(other)
    if len(connected) != len(bounds):
        raise ValueError('Detached parts')
    if profile['kind'] != 'Other' and 'lens' not in bounds:
        raise ValueError('No emissive aperture')
    shells = [box for role, box in bounds.items() if role != 'lens']
    if shells:
        lo = np.min([a for a, b in shells], axis=0)
        hi = np.max([b for a, b in shells], axis=0)
        origin = move(np.array(profile['lens']), 'lens')
        gap = np.linalg.norm(origin-np.clip(origin, lo, hi))
        if gap > max(5, .25*scale):
            raise ValueError(f'Emitter {gap:.1f} cm from body')


def rendered(directory, profiles):
    with (directory/'Fixtures.csv').open(encoding='utf-8-sig', newline='') as file:
        records = {row['Definition']: row for row in csv.DictReader(file)}
    for fixture in profiles:
        row = records[fixture['id']]
        if row['Errors'] or any(note in row['Review'] for note in
                                ('Check part spacing', 'Check lens alignment', 'Check overall size')):
            raise ValueError(f"{row['Model']} {row['Review']} {row['Errors']}")
        if int(row['VisibleParts']) != len(fixture['parts']):
            raise ValueError('Wrong visible part count for '+fixture['source'])
        if int(row['Channels']) != fixture['span']:
            raise ValueError('Mode span mismatch for '+fixture['source'])
        sheet = directory/f"Fixtures-{int(row['Sheet']):02d}.png"
        if not sheet.is_file() or sheet.stat().st_size < 1000:
            raise ValueError(f'Missing rendered sheet {sheet.name}')
    print(f'Pass: {len(profiles)} source profiles matched in Unreal gallery')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=ROOT/'Light Fixtures')
    parser.add_argument('--pack', type=Path, default=ROOT/'Build'/'ShowFixtures')
    parser.add_argument('--gallery', type=Path)
    args = parser.parse_args()
    manifest = json.loads((args.pack/'Fixtures.json').read_text(encoding='utf8'))
    profiles = manifest['fixtures']
    sources(args.source, profiles)
    with (args.pack/'Models.bin').open('rb') as stream:
        validate(stream, profiles)
        stream.seek(0)
        data = stream.read()
    with (args.pack/'Fixtures.csv').open(encoding='utf-8-sig', newline='') as file:
        records = {row['ID']: row for row in csv.DictReader(file)}
    if set(records) != {p['id'] for p in profiles}:
        raise ValueError('CSV and JSON profile lists disagree')
    for fixture in profiles:
        try:
            geometry(data, fixture)
            if fixture['panMax'] or fixture['tiltMax']:
                for fraction in (0., .5, 1.):
                    geometry(data, fixture, fraction)
        except ValueError as error:
            raise ValueError(f"{fixture['source']}: {error}") from error
    print(f'Pass: {len(profiles)} assembled model bounds, connectivity and emitters')
    print(dict(Counter(f['kind'] for f in profiles)))
    if args.gallery:
        rendered(args.gallery, profiles)


if __name__ == '__main__':
    main()

