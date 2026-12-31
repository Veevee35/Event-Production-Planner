"""Pin build inputs and check both Windows archives against the same source."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile


ROOT = Path(__file__).resolve().parents[2]
EXCLUDE = {"Binaries", "Intermediate", "__pycache__", "node_modules", "Saved", ".venv"}


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1048576), b""):
            result.update(block)
    return result.hexdigest()


def inputs():
    names = ["LiveEventTest.uproject", "Config/**/*.ini", "Source/**/*",
             "Plugins/TSAV*/Source/**/*", "Plugins/TSAV*/*.uplugin", "Plugins/TSAV*/Shaders/**/*",
             "Build/ShowPlanner/*", "Build/ShowFixtures/**/*", "Build/ShowMail/*.cs",
             "Build/ShowPackage/*.cs", "Build/ShowServer/companion64/**/*",
             "Build/ShowServer/*", "Build/TSAVModelTools/*", "Build/Installer/*",
             "Build/Pack-Server.py", "Build/Publish-TSAVPlanning.ps1", "Build/Build-CrewHost.ps1",
             "Docs/*.html", "Docs/*.csv", "Docs/Guide/*.png"]
    paths = [p for pattern in names for p in ROOT.glob(pattern)
             if p.is_file() and not EXCLUDE.intersection(p.relative_to(ROOT).parts)
             and not p.name.startswith(("test_", "TestModels"))
             and p.suffix not in {".log", ".pyc", ".exe", ".pdb"}]
    files = {p.relative_to(ROOT).as_posix(): digest(p) for p in sorted(paths)}
    return files, hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


def git(*args):
    return subprocess.check_output(["git", "--no-optional-locks", "-c", "filter.lfs.process=",
        "-c", "filter.lfs.required=false", "-c", "filter.lfs.clean=", *args],
        cwd=ROOT, encoding="utf8").strip()


def verify_commit(repository, commit, files):
    """Compare the built bytes with the release commit even when the build root is dirty."""
    command = ["git", "-C", repository]
    sha = subprocess.check_output(command + ["rev-parse", "--verify", f"{commit}^{{commit}}"],
                                  encoding="ascii").strip()
    with subprocess.Popen(command + ["cat-file", "--batch"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as stream:
        try:
            for path, expected in files.items():
                if path == "Build/ShowFixtures/Models.bin":
                    pack = ROOT / "Build/ShowFixtures/Geometry/manifest.json"
                    if expected != json.loads(pack.read_text())["sha256"]:
                        raise ValueError("Fixture binary differs from the tracked geometry manifest")
                    continue
                stream.stdin.write(f"{sha}:{path}\n".encode())
                stream.stdin.flush()
                header = stream.stdout.readline().split()
                if len(header) != 3 or header[1] != b"blob":
                    raise ValueError(f"Missing build input at {sha}: {path}")
                raw = stream.stdout.read(int(header[2]))
                if stream.stdout.read(1) != b"\n":
                    raise ValueError(f"Truncated Git object {path}")
                if hashlib.sha256(raw).hexdigest() == expected:
                    continue
                local = (ROOT / path).read_bytes()
                if b"\0" in raw or raw.replace(b"\r\n", b"\n") != local.replace(b"\r\n", b"\n"):
                    raise ValueError(f"Release commit differs from built source: {path}")
        finally:
            stream.stdin.close()
    if stream.returncode:
        raise ValueError("Commit verification failed")
    return sha


def check_archive(archive, configuration, stamp):
    windows = archive / "Windows"
    binary = "LiveEventTest" + ("-Win64-Shipping" if configuration == "Shipping" else "") + ".exe"
    exe = Path("Binaries/Win64") / binary
    if digest(windows / "LiveEventTest" / exe) != digest(ROOT / exe):
        raise ValueError(f"Stale {configuration} executable")
    for name, sha in stamp["inputs"].items():
        if name.startswith("Build/ShowPlanner/") and digest(windows / name[6:]) != sha:
            raise ValueError(f"Stale {configuration} planner file {name}")
    kit = windows / "ShowServer/PlannerServer.zip"
    with zipfile.ZipFile(kit) as z:
        for name in ("server.py", "rehearsal69.py", "sw.js"):
            if z.read(name) != (ROOT / "Build/ShowServer" / name).read_bytes().replace(b"\r\n", b"\n"):
                raise ValueError(f"Stale server component {name}")
    return {**stamp, "configuration": configuration, "executable": digest(windows / "LiveEventTest" / exe),
            "server": digest(kit), "host": digest(windows / "ShowServer/PlannerCrew.exe")}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--create", action="store_true")
    parser.add_argument("--dev", type=Path)
    parser.add_argument("--shipping", type=Path)
    parser.add_argument("--repository", type=Path, default=ROOT)
    parser.add_argument("--commit", help="cross-check the release commit before recording it")
    args = parser.parse_args()
    files, sha = inputs()
    head = git("rev-parse", "HEAD")
    version = (ROOT / "Build/Installer/version.txt").read_text().strip()
    if args.create:
        dirty = bool(git("status", "--porcelain", "--untracked-files=normal", "--",
                         "Source", "Config", "Build", "Plugins", "Docs", "*.uproject"))
        stamp = dict(version=version, head=head, dirty=dirty, source_sha256=sha, inputs=files)
        args.manifest.parent.mkdir(parents=True, exist_ok=True)
        with args.manifest.open("x", encoding="utf8") as out:
            json.dump(stamp, out, indent=2)
    else:
        stamp = json.loads(args.manifest.read_text(encoding="utf8"))
        if (stamp["version"], stamp["head"], stamp["source_sha256"]) != (version, head, sha):
            changed = sorted(k for k in files.keys() | stamp["inputs"].keys() if files.get(k) != stamp["inputs"].get(k))
            raise ValueError(f"Build version, commit or source changed. Changed paths {changed[:10]}")
    if args.commit:
        stamp["release_commit"] = verify_commit(args.repository, args.commit, files)
        print("Verified release commit", stamp["release_commit"])
    archives = {}
    for target, folder in (("Development", args.dev), ("Shipping", args.shipping)):
        if folder:
            archives[target] = check_archive(folder, target, stamp)
    for field in ("server", "host"):
        if len({a[field] for a in archives.values()}) > 1:
            raise ValueError(f"Development and Shipping differ on {field}")
    for target, data in archives.items():
        path = (args.dev if target == "Development" else args.shipping) / "BuildIdentity.json"
        path.write_text(json.dumps(data, indent=2), encoding="utf8")
    print(f"{version} {head} dirty={stamp['dirty']} {len(files)} inputs {sha}", *archives)


if __name__ == "__main__":
    main()
