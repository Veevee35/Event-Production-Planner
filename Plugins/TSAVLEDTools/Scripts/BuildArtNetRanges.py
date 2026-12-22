"""Extract safe working ranges for shared optical channels from the local GDTF library.

Run from the Event Production Planner project after rebuilding ShowFixtures. The standalone only needs
the derived limits. Missing or conflicting functions are deliberately left out.
"""
from collections import Counter
from io import BytesIO
import json
from pathlib import Path
import re
from xml.etree import ElementTree as ET
from zipfile import ZipFile, BadZipFile

ROOT = Path(__file__).resolve().parents[3]
PACK = ROOT / 'Build/ShowFixtures'
FIELDS = {
    'shutter1': 'shutter', 'shutter': 'shutter',
    'iris': 'iris', 'gobo1pos': 'goboaxis', 'gobo1posrotate': 'goboaxis',
    'prism1pos': 'prismaxis', 'prism1posrotate': 'prismaxis',
    'gobo1': 'gobo', 'color1': 'colorwheel', 'prism1': 'prism',
}


def number(value, width):
    """Read a GDTF DMXValue. Normal conversion repeats bytes; 's' shifts."""
    v = re.fullmatch(r'(\d+)/([1-4])(s?)', value or '')
    if not v:
        raise ValueError('Invalid DMXValue')
    n, size = int(v[1]), int(v[2])
    raw = n.to_bytes(size, 'big')
    return int.from_bytes((raw + (bytes(width) if v[3] else raw * 3))[:width], 'big')


def segment(channel, name, width):
    scale = (1 << (width * 8)) - 1
    funcs = sorted(((number(f.get('DMXFrom', '0/1'), width), f)
                    for f in channel.findall('LogicalChannel/ChannelFunction')), key=lambda pair: pair[0])
    limits = {}
    for idx, (lo, fn) in enumerate(funcs):
        hi = funcs[idx+1][0] - 1 if idx+1 < len(funcs) else scale
        if hi < lo or (idx and lo == funcs[idx-1][0]):
            # Multiple conditions at the same address require a mode master.
            return {}
        if fn.get('ModeMaster'):
            continue
        attr = fn.get('Attribute', name).lower()
        a, b = float(fn.get('PhysicalFrom', '0')), float(fn.get('PhysicalTo', '1'))
        ascending = [lo, hi] if a <= b else [hi, lo]
        if attr in ('shutter1', 'shutter'):
            # Prefer a labelled open point. Never use the upper end of an
            # unrelated pulse, random, or strobe function as the default.
            for item in fn.findall('ChannelSet'):
                label = item.get('Name', '').strip().lower().replace('_', ' ')
                if re.search(r'\b(?:open|leds? on)\b', label) and not re.search(r'clos|random|pulse|strob|flash', label):
                    value = number(item.get('DMXFrom'), width)
                    if lo <= value <= hi:
                        limits.setdefault('open', [value, value])
            if a >= .99 and b >= .99:
                limits.setdefault('open', [lo, lo])
        elif attr == 'shutter1strobe' and hi > lo:
            limits.setdefault('strobe', ascending)
        elif attr == 'iris':
            limits.setdefault('iris', ascending)
        elif attr in ('gobo1pos', 'prism1pos'):
            limits.setdefault('index', [lo, hi])
        elif attr == 'gobo1posrotate' and a < 0 < b:
            limits.setdefault('spin', [lo, hi])
        elif attr in ('gobo1', 'color1', 'prism1') and name == attr:
            limits.setdefault('wheel', [lo, hi])
    return {key: [n / scale for n in bounds] for key, bounds in limits.items()}


def read_modes(xml, fixture_id, only=None):
    for mode in ET.fromstring(xml).findall('FixtureType/DMXModes/DMXMode'):
        name = mode.get('Name') or 'Default'
        if only and only != name:
            continue
        limits = {}
        for channel in mode.findall('DMXChannels/DMXChannel'):
            logical = channel.find('LogicalChannel')
            attr = logical.get('Attribute', '').lower() if logical is not None else ''
            width = len(re.findall(r'\d+', channel.get('Offset', '')))
            if attr not in FIELDS or not 1 <= width <= 4:
                continue
            key = FIELDS[attr]
            try:
                data = segment(channel, attr, width)
            except (ValueError, OverflowError):
                data = {}
            if key in limits and limits[key] != data:
                # Avoid guessing when the same attribute has different ranges.
                limits[key] = {}
            else:
                limits[key] = data
        valid = {k: v for k, v in limits.items() if v}
        if valid:
            yield fixture_id + '\n' + name, valid


def build():
    result = {}
    for asset in sorted((ROOT / 'Content/DMX/GDTF_Fixtures').glob('*.uasset')):
        # Read just the embedded GDTF zip in the Unreal import asset.
        data = asset.read_bytes()
        start, end = data.find(b'PK\x03\x04'), data.rfind(b'PK\x05\x06')
        if start < 0 or end < start:
            continue
        try:
            with ZipFile(BytesIO(data[start:end+22])) as archive:
                result.update(read_modes(archive.read('description.xml'), asset.stem))
        except (BadZipFile, KeyError, ET.ParseError):
            print('Skipped damaged source', asset.name)
    sources = {p.name: p for p in (ROOT / 'Light Fixtures').rglob('*.gdtf')}
    for profile in json.loads((PACK / 'Fixtures.json').read_text(encoding='utf8'))['fixtures']:
        if profile.get('unsafe') or profile.get('invalid') or profile['kind'] == 'Other':
            continue
        with ZipFile(sources[profile['source']]) as archive:
            result.update(read_modes(archive.read('description.xml'), profile['id'], profile['mode']))
    demo = result['Chauvet_Professional_Maverick_Force_1_Spot_31_05_2023_1\n32ch']
    assert demo['shutter']['open'][0] == 4/255
    assert demo['iris']['iris'] == [63/255, 0.0]
    assert demo['shutter']['strobe'] == [8/255, 76/255]
    assert all(0 <= v <= 1 for mode in result.values() for field in mode.values()
               for bounds in field.values() for v in bounds)
    payload = json.dumps(result, ensure_ascii=True, separators=(',', ':'), sort_keys=True)
    (PACK / 'OutputRanges.json').write_text(payload + '\n', encoding='utf8')
    print(len(result), 'modes', Counter(k for mode in result.values() for k in mode))


if __name__ == '__main__':
    build()
