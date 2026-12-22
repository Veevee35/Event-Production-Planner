"""Build Event Production Planner on a native Linux or macOS UE 5.9 host."""
import argparse
import csv
import gzip
import hashlib
import json
import os
from pathlib import Path
import platform
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile

BUILD = Path(__file__).resolve().parent
ROOT = BUILD.parent
DOCS = ROOT / "Docs"
APP = "Event Production Planner"
PROJECT = "LiveEventTest"
MAP = "TSAV/App/L_TSAV_App"
FIXTURES = BUILD / "ShowFixtures"
MANIFEST = FIXTURES / "Geometry/manifest.json"
SAMPLES = ("Scene-Stack-Practice.tsav", "FOH-Cable-Practice.tsav")
NOTICES = ("CEF3_Chromium_License.txt", "Freetype2.14.1_License.TXT", "NDI SDK_v6.license",
           "oneTBB_LICENSE.txt", "libOgg_v1.3.5.LICENSE.txt", "OggVorbis1.2.0_License.txt",
           "Opus_v1.5.LICENSE", "madler_zlib_v1.3.1.license", "libPNG_v1.6.44_License.txt",
           "openssl_openssl_v3.4.1.license", "Vulkan_License.txt")


def require(path):
    if not path.is_file() or not path.stat().st_size:
        raise FileNotFoundError(f"Missing or empty file: {path}")
    with path.open("rb") as stream:
        if stream.read(42).startswith(b"version https://git-lfs.github.com/"):
            raise ValueError(f"Git LFS pointer at {path}. Run git lfs pull.")
    return path


def sha256(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def restore_models(dest):
    """Reconstruct in staging only. Never replace local geometry or trust a stale cache."""
    catalog = json.loads(require(MANIFEST).read_text("utf-8"))
    if not catalog["entries"]:
        raise ValueError("Empty fixture manifest")
    with dest.open("xb") as output:
        for n, item in enumerate(catalog["entries"]):
            block = MANIFEST.parent / f"{n:04}.gz"
            if item["file"] != block.name or sha256(require(block)) != item["sha256"]:
                raise ValueError(f"Damaged or out-of-order fixture block {block.name}")
            with gzip.open(block, "rb") as data:
                shutil.copyfileobj(data, output)
    if sha256(dest) != catalog["sha256"]:
        raise ValueError("Models.bin checksum mismatch")


def app_icons():
    """Reuse the original PNG streams in the multi-size Windows icon."""
    ico = require(BUILD / "Windows/Application.ico").read_bytes()
    png = {}
    for i in range(struct.unpack_from("<H", ico, 4)[0]):
        width, size, pos = struct.unpack_from("<B7xII", ico, 6 + i * 16)
        if ico[pos:pos + 4] == b"\x89PNG":
            png[width or 256] = ico[pos:pos + size]
    chunks = b"".join(code + struct.pack(">I", len(png[w]) + 8) + png[w]
                      for w, code in [(128, b"ic07"), (256, b"ic08")])
    return png[256], b"icns" + struct.pack(">I", 8 + len(chunks)) + chunks


def prepare_support(dest):
    fixtures = dest / "ShowFixtures"
    planner = dest / "ShowPlanner"
    fixtures.mkdir(parents=True)
    planner.mkdir()
    restore_models(fixtures / "Models.bin")
    for filename in ("Fixtures.json", "Fixtures.csv", "OutputRanges.json"):
        shutil.copy2(require(FIXTURES / filename), fixtures)
    index = require(BUILD / "ShowPlanner/index.html")
    for filename in ["index.html", *re.findall(r'(?:src|href)="/([\w.-]+)"', index.read_text("utf-8"))]:
        shutil.copy2(require(index.parent / filename), planner)
    for name in ("app.js", "AppIcon.png", "app.css"):
        require(planner / name)


def run_uat(engine, target, config, output):
    uat = require(engine / "Build/BatchFiles/RunUAT.sh")
    # Use the native Metal/Vulkan cook, never the Windows TSAVDX12 custom profile.
    subprocess.run(["bash", str(uat), "BuildCookRun", f"-project={ROOT / (PROJECT + '.uproject')}",
                    "-noP4", f"-platform={target}", f"-clientconfig={config}", "-build", "-cook",
                    "-stage", "-package", "-nodebuginfo", "-pak", "-iostore", "-archive",
                    f"-archivedirectory={output}", f"-map=/Game/{MAP}",
                    "-AdditionalCookerOptions=-SkipZenStore -EnablePlugins=Cascade "
                    "-DisablePlugins=SuperStage,TSAVPrevisTools,VirtualScouting,ModelContextProtocol",
                    "-utf8output"], check=True, cwd=ROOT)
    stage = output / target
    if target == "Mac":
        apps = list(stage.glob(f"{PROJECT}*.app"))
        if len(apps) != 1:
            raise ValueError(f"Expected one Xcode app in {stage}")
        stage = apps[0]
    return stage


def runtime(stage, target):
    return stage / "Contents/UE" if target == "Mac" else stage


def executable(stage, target, config):
    if target == "Mac":
        info = plistlib.loads(require(stage / "Contents/Info.plist").read_bytes())
        return require(stage / "Contents/MacOS" / info["CFBundleExecutable"])
    binary = PROJECT if config == "Development" else f"{PROJECT}-Linux-Shipping"
    return require(stage / PROJECT / "Binaries/Linux" / binary)


def sign_local(stage):
    # Runtime files inside Contents/UE and Info.plist changed after Xcode signed the bundle.
    subprocess.run(["/usr/bin/codesign", "--force", "--sign", "-", "--preserve-metadata=entitlements",
                    str(stage)], check=True)
    subprocess.run(["/usr/bin/codesign", "--verify", "--strict", str(stage)], check=True)


def sample_content(stage, target, review):
    """Run the native Development package in isolated profiles, never the operator's saved shows."""
    exe = executable(stage, target, "Development")
    if target == "Mac":
        sign_local(stage)
    cases = [
        ("Practice", ["-ExecCmds=tsav.PracticeScenesAndQuit", "-NullRHI"], "TSAV_PRACTICE_PASS"),
        ("Cable", ["-TSAVCableQA", "-NullRHI"], "TSAV_CABLE_PASS"),
        ("Fixtures", ["-ExecCmds=tsav.ValidateFixturesAndQuit", "-TSAVFixtureSheets",
                      "-RenderOffscreen", "-nopsoPrecache", "-NoShaderPipelineCache"], "TSAV_FIXTURE_AUDIT_PASS"),
    ]
    for name, flags, marker in cases:
        profile = review / name
        profile.mkdir(parents=True)
        log = profile / "Runtime.log"
        subprocess.run([str(exe), "-unattended", "-NoSound", "-NoSplash", "-windowed",
                        "-ResX=1600", "-ResY=900", f"-abslog={log}", f"-UserDir={profile}", *flags],
                       cwd=exe.parent, check=True, timeout=1800)
        text = require(log).read_text("utf-8-sig", errors="replace")
        if marker not in text or "Fatal error:" in text or "Ensure condition failed" in text:
            raise ValueError(f"{name} failed. See {log}")


def guides(dest, review, target, version):
    gallery = dest / "FixtureReview"
    gallery.mkdir()
    source = review / "Fixtures/Saved/FixtureReview"
    with require(source / "Fixtures.csv").open(encoding="utf-8-sig", newline="") as stream:
        profiles = sum(1 for _ in csv.DictReader(stream))
    if not profiles:
        raise ValueError("Empty fixture gallery")
    pages = [f"Fixtures-{i+1:02d}.png" for i in range((profiles + 63) // 64)]
    for name in ["Fixtures.html", "Fixtures.csv", "Parts.csv", *pages]:
        shutil.copy2(require(source / name), gallery)
    guide = dest / "Guide"
    guide.mkdir()
    for name, origin in zip(SAMPLES, ("Practice", "Cable")):
        shutil.copy2(require(review / origin / "Saved" / name), guide)
    for source in [DOCS / "Guide/FOH-Cable-Practice.csv", *(DOCS / "Guide").glob("*.png")]:
        shutil.copy2(require(source), guide)
    for name in ("Audio-catalog.csv", "Scene-Stack.html", "Light-Options.html"):
        shutil.copy2(require(DOCS / name), dest)
    launch = ("Open Event Production Planner.app in Finder." if target == "Mac" else
              "Extract the full folder and run ./\"Event Production Planner.sh\" inside it.")
    for name in ("Start-Here.html", "Standalone.md"):
        text = require(DOCS / name).read_text("utf-8-sig").split("## Build and check")[0]
        text = re.sub(r"<p>Extract the whole Windows folder.*?</p>", f"<p>{launch}</p>", text)
        text = re.sub(r"^1\. Double-click .*\.cmd.*$", "1. " + launch, text, flags=re.M)
        text = re.sub(r"Requires a compatible local Windows installation of SketchUp\.[^|]*",
                      "Export a GLB or OBJ from SketchUp first. ", text)
        text = text.replace("SKP uses SketchUp for Windows.", "Export SKP files to GLB or OBJ first.")
        text = text.replace("in Program Files", "on this computer").replace("Included Windows", "Included")
        text = text.replace("Windows Development build", f"{target} {version}").replace("for Windows", f"for {target}")
        text = text.replace("WINDOWS &nbsp; /", f"{target} &nbsp; /").replace("the Windows folder", "the app files")
        (dest / name).write_text(text, encoding="utf-8")


def brand(stage, target, version):
    png, icns = app_icons()
    if target == "Mac":
        plist = stage / "Contents/Info.plist"
        info = plistlib.loads(require(plist).read_bytes())
        info.update(CFBundleName=APP, CFBundleDisplayName=APP, CFBundleShortVersionString=version,
                    CFBundleVersion=version, CFBundleIconFile="Planner.icns")
        info.pop("CFBundleIconName", None)
        (stage / "Contents/Resources/Planner.icns").write_bytes(icns)
        plist.write_bytes(plistlib.dumps(info))
        return stage.rename(stage.with_name(f"{APP}.app"))
    (stage / f"{APP}.png").write_bytes(png)
    launcher = require(stage / f"{PROJECT}.sh").rename(stage / f"{APP}.sh")
    # UAT's launcher uses xargs to resolve its own filename, which can break
    # after branding or when installed in a path containing spaces.
    binary = executable(stage, target, "Shipping").relative_to(stage).as_posix()
    launcher.write_text('#!/bin/sh\nset -eu\nroot=$(dirname -- "$(readlink -f -- "$0")")\n'
                        f'exec "$root/{binary}" {PROJECT} "$@"\n', encoding="utf-8", newline="\n")
    launcher.chmod(0o755)
    return stage.rename(stage.with_name(APP))


def verify(stage, target):
    root = runtime(stage, target)
    exe = executable(stage, target, "Shipping")
    converter = root / "TSAVModelTools/TSAVSketchUp"
    for binary in [exe, converter, root / "Engine/Binaries" / target / "EpicWebHelper"]:
        if not os.access(require(binary), os.X_OK):
            raise ValueError(f"Missing executable permission on {binary}")
    ndi = "libndi.dylib" if target == "Mac" else "libndi.so.6"
    require(root / "Engine/Plugins/Media/NDIMedia/Binaries/ThirdParty" / target / ndi)
    for ext in ("pak", "utoc", "ucas"):
        paks = root / PROJECT / "Content/Paks"
        if not any(p.stat().st_size for p in paks.glob(f"*.{ext}")):
            raise ValueError(f"No {ext} in {paks}")
    for filename in ("ShowPlanner/index.html", "ShowPlanner/app.js", "ShowPlanner/AppIcon.png",
                     "ShowFixtures/Fixtures.json", "ShowFixtures/OutputRanges.json", "ShowFixtures/Fixtures.csv",
                     "Start-Here.html", "Guide/HouseLights.png", "FixtureReview/Fixtures.html",
                     "FixtureReview/Fixtures-01.png", "TSAVModelTools/TSAVSketchUp.dll"):
        require(root / filename)
    if sha256(require(root / "ShowFixtures/Models.bin")) != json.loads(MANIFEST.read_text("utf-8"))["sha256"]:
        raise ValueError("Damaged geometry in packaged app")
    samples = {require(root / "Guide" / name) for name in SAMPLES}
    for file in stage.rglob("*"):
        if file.is_symlink() and (os.path.isabs(os.readlink(file)) or not file.resolve().is_relative_to(stage)):
            raise ValueError(f"Nonportable symlink: {file}")
        if file.name.lower() == "saved" or file.suffix.lower() in {".log", ".key", ".pdb", ".tsavmodel", ".dmp"}:
            raise ValueError(f"Unexpected release file: {file}")
        if file.suffix.lower() == ".tsav" and file not in samples:
            raise ValueError(f"Unexpected show: {file}")


def archive(stage, target, dest):
    # Keep framework links, executable bits and file names containing spaces.
    if target == "Mac":
        subprocess.run(["/usr/bin/ditto", "-c", "-k", "--keepParent", str(stage), str(dest)], check=True)
        with zipfile.ZipFile(dest) as bundle:
            if bundle.testzip() or f"{stage.name}/Contents/Info.plist" not in bundle.namelist():
                raise ValueError(f"Invalid app archive: {dest}")
    else:
        def neutral_owner(entry):
            # UAT manifests next to the game can contain local build paths.
            if entry.name.startswith(f"{APP}/Manifest_") and entry.name.endswith(".txt"):
                return None
            entry.uid = entry.gid = 0
            entry.uname = entry.gname = ""
            if entry.name == f"{APP}/{APP}.sh":
                entry.mode = 0o755
            return entry
        with tarfile.open(dest, "x:gz", compresslevel=5) as bundle:
            bundle.add(stage, arcname=APP, filter=neutral_owner)
        with tarfile.open(dest, "r:gz") as bundle:
            launcher = bundle.getmember(f"{APP}/{APP}.sh")
            if not launcher.mode & 0o111 or not bundle.getmember(f"{APP}/ShowFixtures/Models.bin").size:
                raise ValueError(f"Invalid Linux archive: {dest}")
    checksum = sha256(require(dest))
    dest.with_name(dest.name + ".sha256").write_text(f"{checksum}  {dest.name}\n", encoding="ascii")
    print(f"{checksum}  {dest}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--unreal-root", type=Path, default=os.environ.get("UE_ROOT"),
                        help="Unreal Engine 5.9 directory containing Engine")
    parser.add_argument("--output", type=Path, default=ROOT / "Saved/DesktopRelease")
    parser.add_argument("--check-inputs", action="store_true", help="Check portable data on any host and exit")
    args = parser.parse_args()
    version = (BUILD / "Installer/version.txt").read_text("utf-8-sig").strip()
    config = (ROOT / "Config/DefaultGame.ini").read_text("utf-8-sig")
    if not re.fullmatch(r"\d+\.\d+\.\d+", version) or f"ProjectVersion={version}" not in config.splitlines():
        parser.error("Build/Installer/version.txt and ProjectVersion must match")
    require(ROOT / "Content" / (MAP + ".umap"))
    if args.check_inputs:
        with tempfile.TemporaryDirectory() as tmp:
            prepare_support(Path(tmp))
            app_icons()
        print(f"{APP} {version}: map, fixture data, planner and icons passed")
        return
    host = (sys.platform, platform.machine().lower())
    supported = {("darwin", "arm64"): ("Mac", "osx-arm64"), ("darwin", "x86_64"): ("Mac", "osx-x64"),
                 ("linux", "x86_64"): ("Linux", "linux-x64")}
    if host not in supported or not args.unreal_root:
        parser.error("Use a native Mac or x86-64 Linux host and set --unreal-root")
    target, rid = supported[host]
    engine = args.unreal_root.resolve() / "Engine"
    build = json.loads(require(engine / "Build/Build.version").read_text("utf-8-sig"))
    if (build["MajorVersion"], build["MinorVersion"]) != (5, 9):
        parser.error("Unreal Engine 5.9 is required")
    work = args.output.resolve() / f"{version}-{rid}"
    work.mkdir(parents=True, exist_ok=False)
    support = work / "Support"
    prepare_support(support)
    tools = require(BUILD / "TSAVModelTools/TSAVModelTools.csproj")
    subprocess.run(["dotnet", "publish", str(tools), "-c", "Release", "-r", rid, "--self-contained", "true",
                    "-p:DebugType=None", "-p:DebugSymbols=false", "--artifacts-path", str(work / "dotnet"),
                    "-o", str(support / "TSAVModelTools")], check=True)
    subprocess.run([sys.executable, "-B", str(tools.with_name("TestModels.py")),
                    str(support / "TSAVModelTools/TSAVSketchUp")], check=True)
    notices = support / "ThirdPartyNotices"
    notices.mkdir()
    for name in NOTICES:
        shutil.copy2(require(engine / "Source/ThirdParty/Licenses" / name), notices)
    dev = run_uat(engine, target, "Development", work / "Development")
    shutil.copytree(support, runtime(dev, target), dirs_exist_ok=True)
    sample_content(dev, target, work / "Review")
    guides(support, work / "Review", target, version)
    stage = run_uat(engine, target, "Shipping", work / "Shipping")
    shutil.copytree(support, runtime(stage, target), dirs_exist_ok=True)
    stage = brand(stage, target, version)
    verify(stage, target)
    if target == "Mac":
        sign_local(stage)
    extension = "zip" if target == "Mac" else "tar.gz"
    archive(stage, target, work / f"Event-Production-Planner-{version}-{rid}.{extension}")


if __name__ == "__main__":
    main()
