"""Reproducible Android Crew test packaging on Windows, without Gradle or a shared signing secret."""
import argparse, hashlib, os, secrets, shutil, subprocess, sys, tempfile, urllib.request, zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
repo = root.parent
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("--work", type=Path, default=root / "out")
ap.add_argument("--sdk", type=Path, default=os.environ.get("ANDROID_HOME", r"C:\Program Files (x86)\Android\android-sdk"))
ap.add_argument("--jdk", type=Path, default=os.environ.get("JAVA_HOME", r"C:\Program Files\Android\openjdk\jdk-21.0.13.1"))
ap.add_argument("--tools", default="37.0.0")
ap.add_argument("--keydir", type=Path, default=root / "signing")
ap.add_argument("--compile-only", action="store_true")
args = ap.parse_args()
work, signing = args.work.resolve(), args.keydir.resolve()
lib = work / "lib"
lib.mkdir(exist_ok=True,parents=True)
jdk, bt, android = args.jdk / "bin", args.sdk / "build-tools" / args.tools, args.sdk / "platforms/android-36/android.jar"
def run(*cmd):
    subprocess.run(list(map(str,cmd)),check=True)
def dependency(name, sha):
    target = lib / name.split("/")[-1]
    if not target.exists():
        with urllib.request.urlopen("https://repo.maven.apache.org/maven2/" + name,timeout=45) as f:
            data=f.read()
        if hashlib.sha256(data).hexdigest()!=sha: raise RuntimeError("Unverified " + name)
        target.write_bytes(data)
    if hashlib.sha256(target.read_bytes()).hexdigest()!=sha: raise RuntimeError("Corrupt " + name)
    return target
okhttp=dependency("com/squareup/okhttp3/okhttp/3.14.9/okhttp-3.14.9.jar","2570fab55515cbf881d7a4ceef49fc515490bc027057e666776a2832465aeca0")
okio=dependency("com/squareup/okio/okio/1.17.2/okio-1.17.2.jar","f80ce42d2ffac47ad4c47e1d6f980d604d247ceb1a886705cf4581ab0c9fe2b8")
def build(d):
    for folder in ("assets","classes","dex","generated"): (d/folder).mkdir()
    shutil.copytree(root/"res",d/"res")
    shutil.copytree(root/"assets",d/"assets",dirs_exist_ok=True)
    source=repo/"Build/ShowPlanner"
    for name in ("AppIcon.png","jsQR.js"): shutil.copyfile(source/name,d/"assets"/name)
    shutil.copyfile(source/"AppIcon.png",d/"res/drawable/crew.png")
    license_text=(source/"jsQR.js").read_text(encoding="utf8").split("*/",1)[0].lstrip("/*!")
    (d/"assets/licenses.txt").write_text("OkHttp 3.14.9 and Okio 1.17.2 · Copyright Square, Inc.\nApache License 2.0\n\n"+license_text,encoding="utf8")
    run(bt/"aapt2.exe","compile","--dir",d/"res","-o",d/"compiled.zip")
    run(bt/"aapt2.exe","link","-I",android,"--manifest",root/"AndroidManifest.xml","--java",d/"generated","-A",d/"assets","-o",d/"base.apk",d/"compiled.zip")
    run(jdk/"javac.exe","-encoding","UTF-8","-source","8","-target","8","-Xlint:-options","-bootclasspath",
        os.pathsep.join(map(str,[android,bt/"core-lambda-stubs.jar"])),"-cp",os.pathsep.join(map(str,[okhttp,okio])),
        "-d",d/"classes",*sorted((root/"src").rglob("*.java")),*sorted((d/"generated").rglob("*.java")))
    if args.compile_only: return
    with zipfile.ZipFile(d/"classes.jar","w") as z:
        for p in sorted((d/"classes").rglob("*.class")): z.write(p,p.relative_to(d/"classes").as_posix())
    run(jdk/"java.exe","-cp",bt/"lib/d8.jar","com.android.tools.r8.D8","--release","--min-api","28","--lib",android,
        "--output",d/"dex",d/"classes.jar",okhttp,okio)
    with zipfile.ZipFile(d/"base.apk","a") as z:
        z.write(d/"dex/classes.dex","classes.dex")
        for asset in ("index.html","crew.js","demo.js","monitor.js","crew.css","monitor.css","AppIcon.png","jsQR.js","licenses.txt"):
            if z.getinfo("assets/"+asset).file_size<20: raise RuntimeError("Missing "+asset)
    run(bt/"zipalign.exe","-f","4",d/"base.apk",d/"aligned.apk")
    signing.mkdir(exist_ok=True,parents=True)
    store,secret=signing/"crew-dev.p12",signing/"password.txt"
    if not store.exists() and not secret.exists(): secret.write_text(secrets.token_urlsafe(32),encoding="ascii")
    os.environ["CREW_KEY_PASS"]=secret.read_text(encoding="ascii").strip()
    if not store.exists():
        run(jdk/"keytool.exe","-genkeypair","-alias","crew-dev","-keystore",store,"-storetype","PKCS12",
            "-storepass:env","CREW_KEY_PASS","-keyalg","RSA","-keysize","3072","-validity","7300",
            "-dname","CN=EPP Crew Local Test,O=Tenth Son Consulting")
    apk=d/"EPP-Crew-0.3.0.apk"
    signer=[jdk/"java.exe","-jar",bt/"lib/apksigner.jar"]
    run(*signer,"sign","--ks",store,"--ks-key-alias","crew-dev","--ks-pass","env:CREW_KEY_PASS",
        "--v4-signing-enabled","false","--out",apk,d/"aligned.apk")
    del os.environ["CREW_KEY_PASS"]
    run(*signer,"verify","--verbose","--print-certs",apk)
    run(bt/"zipalign.exe","-c","4",apk)
    dest=work/apk.name
    shutil.copyfile(apk,dest)
    sha=hashlib.sha256(dest.read_bytes()).hexdigest()
    dest.with_suffix(".apk.sha256").write_text(sha+"  "+dest.name+"\n",encoding="ascii")
    print(dest,sha)
with tempfile.TemporaryDirectory(dir=work) as temp: build(Path(temp))
