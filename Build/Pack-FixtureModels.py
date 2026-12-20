"""Store the ShowFixtures mesh pack as portable, individually verifiable blocks."""
import gzip
import hashlib
import json
from pathlib import Path

pack = Path(__file__).resolve().parent / "ShowFixtures"
blocks = pack / "Geometry"
blocks.mkdir(exist_ok=True)
geometry = pack / "Models.bin"
digest = hashlib.sha256()
entries = []
with geometry.open("rb") as source:
    while raw := source.read(4 * 1024 * 1024):
        digest.update(raw)
        block = gzip.compress(raw, compresslevel=6, mtime=0)
        name = f"{len(entries):04d}.gz"
        (blocks / name).write_bytes(block)
        entries.append({"file": name, "sha256": hashlib.sha256(block).hexdigest()})
assert entries
manifest = {"sha256": digest.hexdigest(), "entries": entries}
(blocks / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf8")
print(f"{len(entries)} geometry blocks, SHA-256 {digest.hexdigest()}")
