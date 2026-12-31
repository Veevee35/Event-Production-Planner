"""Package the signed Android phone test and a disposable 6.10.1 server. Never copy signing material."""
import argparse
import hashlib
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parent
APK = "EPP-Crew-0.3.0.apk"
KIT = "EPP-Crew-Test-Kit-0.3.0.zip"
WHEEL = "segno-1.6.6-py3-none-any.whl"


def checked(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Unexpected checksum for {path.name}")
    return data


def bundle(work, server, out):
    checksum = (work / (APK + ".sha256")).read_bytes()
    digest, name = checksum.decode("ascii").split()
    if name != APK:
        raise ValueError("Incorrect APK filename")
    contents = {
        APK: checked(work / APK, digest), APK + ".sha256": checksum,
        "PlannerServer.zip": checked(server, "2c18418f1636b3b7c1ca3d882fbaf0af41efcb54c0a0e519a97e008b2857740f"),
        "lib/" + WHEEL: checked(work / "lib" / WHEEL, "28c7d081ed0cf935e0411293a465efd4d500704072cdb039778a2ab8736190c7"),
    }
    for name in ("README.md", "Practice.py", "Start-Practice.cmd", "Install-S24.py", "Install-S24.cmd"):
        data = (ROOT / "Practice" / name).read_bytes()
        if name.endswith(".cmd"):
            data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
        contents[name] = data
    for name in ("README.md", "patterns.py", "ndi_return.py", "test_video.py"):
        contents["Video/" + name] = (ROOT / "Video" / name).read_bytes()
    if out.exists() and any(out.iterdir()):
        raise FileExistsError("Use an empty destination for every new build.")
    out.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out / KIT, "x", zipfile.ZIP_DEFLATED) as z:
        for name, data in contents.items():
            dest = out / name
            dest.parent.mkdir(exist_ok=True)
            dest.write_bytes(data)
            z.writestr(name, data)
    with zipfile.ZipFile(out / KIT) as z:
        if set(z.namelist()) != set(contents) or any(z.read(n) != data for n, data in contents.items()):
            raise ValueError("Kit verification failed")
    kit_hash = hashlib.sha256((out / KIT).read_bytes()).hexdigest()
    (out / (KIT + ".sha256")).write_text(kit_hash + "  " + KIT + "\n", encoding="ascii")
    print("Verified", len(contents), "kit files in", out)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, default=ROOT / "out")
    parser.add_argument("--server", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    bundle(args.work, args.server, args.out)
