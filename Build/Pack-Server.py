"""Build and byte-check the optional network server from an explicit source list."""
import sys
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
kit = Path(sys.argv[1])
files = [root / 'ShowServer' / f for f in
         ('server.py','companion63.js','companion63.py','gateway63.py','soak63.py','rehearse.py','switchwatch.py','studio.py','live.py','resilience.py','cluster.py', 'channels.py', 'deltas.py', 'portal.html', 'portal.js', 'portal.css', 'sw.js', 'README.md')]
files.extend(root / 'ShowPlanner' / f for f in ('jsQR.js','stations63.js','sheets62.js','live-ui.css','live-ui.js','beltpack.html','beltpack.js','channels.js','channel-audio.js','channels.css'))
files.extend(root.parent / 'Docs' / f for f in ('Intercom63.md','Caller63.md','Spatial63.md','Workflow63.md','Readiness63.md','Design62.md','Caller62.md','AV62.md','Intercom62.md','Purchasing62.md','Resilience.md','Intercom.md'))
with zipfile.ZipFile(kit, 'w') as archive:
    for path in files:
        archive.writestr(zipfile.ZipInfo(path.name), path.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
with zipfile.ZipFile(kit) as archive:
    if archive.namelist() != [f.name for f in files] or any(archive.read(p.name) != p.read_bytes() for p in files):
        raise RuntimeError("Invalid server kit")
