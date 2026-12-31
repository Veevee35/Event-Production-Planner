"""Build and byte-check the optional network server from an explicit source list."""
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
kit = Path(sys.argv[1])
files = [root / 'ShowServer' / f for f in
         ('server.py','rehearsal69.py','reliability65.py','distributed64.py','showbridge64.cjs','hardware64.py','companion63.js','companion63.py','gateway63.py','soak63.py','rehearse.py','switchwatch.py','studio.py','live.py','resilience.py','cluster.py', 'channels.py', 'deltas.py', 'portal.html', 'portal.js', 'portal.css', 'sw.js', 'README.md')]
files.extend(root / 'ShowPlanner' / f for f in ('jsQR.js','hardware64.js','hardware64.css','stations63.js','sheets62.js','live-ui.css','live-ui.js','beltpack.html','beltpack.js','channels.js','channel-audio.js','channels.css'))
files.extend(root.parent / 'Docs' / f for f in ('FirstEvent66.md','Workspace65.md','Comms65.md','Studio65.md','Broadcast65.md','Planning65.md','Intercom64.md','Hardware64.md','AV64.md','Company64.md','Reliability64.md','Intercom63.md','Caller63.md','Spatial63.md','Workflow63.md','Readiness63.md','Design62.md','Caller62.md','AV62.md','Intercom62.md','Purchasing62.md','Resilience.md','Intercom.md'))
companions = ('companion64/companion/manifest.json','companion64/companion/HELP.md','companion64/package.json','companion64/index.js')
entries = {f.name:f for f in files}
entries.update({name:root / 'ShowServer' / name for name in companions})
for image in ('PixelMap','PortMap','Advanced67','Guests67','Stage67','Review67','Chase67','LightShow67','Switcher67','Opening66','Patterns66','Ids66','Processor66','Podium66','Standby64','Inspector64','Resolve64','Distributed64','Tour64','Venues64','Rider64','Margin64','Package64'):
    name='Guide/'+image+'.png'
    entries[name]=root.parent/'Docs'/name
def payload(path):
    # Keep the Android practice-kit fingerprint stable across Windows checkouts.
    raw = path.read_bytes()
    return raw if path.suffix == '.png' else raw.replace(b'\r\n', b'\n')

with zipfile.ZipFile(kit, 'w') as archive:
    for name,path in entries.items():
        archive.writestr(zipfile.ZipInfo(name), payload(path), compress_type=zipfile.ZIP_DEFLATED)
with zipfile.ZipFile(kit) as archive:
    if archive.namelist() != list(entries) or any(archive.read(n) != payload(p) for n,p in entries.items()):
        raise RuntimeError("Invalid server kit")
