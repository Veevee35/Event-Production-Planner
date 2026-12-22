"""Set Windows file properties on staged Event Production Planner launchers before signing."""

import argparse
import ctypes as ct
import re
import shutil
import struct
import tempfile
from pathlib import Path

PRODUCT = "Event Production Planner"
LANGUAGE = 0x0409  # en-US, the language of the packaged bootstrap
RT_VERSION = 16
RT_RCDATA = 10
kernel = ct.WinDLL("kernel32", use_last_error=True)


def api(name, result, *arguments):
    fn = getattr(kernel, name)
    fn.restype = result
    fn.argtypes = arguments
    return fn


pointer, dword, boolean = ct.c_void_p, ct.c_uint32, ct.c_int
open_image = api("LoadLibraryExW", pointer, ct.c_wchar_p, pointer, dword)
close_image = api("FreeLibrary", boolean, pointer)
find = api("FindResourceExW", pointer, pointer, pointer, pointer, ct.c_uint16)
size = api("SizeofResource", dword, pointer, pointer)
load = api("LoadResource", pointer, pointer, pointer)
lock = api("LockResource", pointer, pointer)
begin = api("BeginUpdateResourceW", pointer, ct.c_wchar_p, boolean)
update = api("UpdateResourceW", boolean, pointer, pointer, pointer, ct.c_uint16, ct.c_char_p, dword)
finish = api("EndUpdateResourceW", boolean, pointer, boolean)


def checked(result):
    if not result:
        raise ct.WinError(ct.get_last_error())
    return result


def read_launcher(path):
    # Map resources only. Never execute the launcher during packaging.
    image = checked(open_image(str(path), None, 0x02 | 0x20))

    def read(kind, name):
        item = checked(find(image, kind, name, LANGUAGE))
        data = checked(lock(checked(load(image, item))))
        return ct.string_at(data, checked(size(image, item)))

    try:
        return read(RT_VERSION, 1), read(RT_RCDATA, 201), read(RT_RCDATA, 202)
    finally:
        close_image(image)


def wide(text):
    return (text + "\0").encode("utf-16le")


def block(key, value="", children=()):
    # VERSIONINFO nodes use lengths in UTF-16 units for text and bytes for binary.
    text = isinstance(value, str)
    if text and value:
        value = wide(value)
    data = bytearray(struct.pack("<HHH", 0, len(value) // (2 if text else 1), int(text)))
    data.extend(wide(key))
    for part in (value, *children):
        if part:
            data.extend(b"\0" * (-len(data) % 4))
            data.extend(part)
    struct.pack_into("<H", data, 0, len(data))
    return data


def version_info(source, version):
    # Preserve the bootstrap's VS_FIXEDFILEINFO flags, OS, file type and dates.
    fixed = bytearray(source[40:92])
    if (source[6:38] != wide("VS_VERSION_INFO") or fixed[:4] != b"\xbd\x04\xef\xfe"
            or not any(wide(name) in source for name in ("BootstrapPackagedGame", PRODUCT))):
        raise ValueError("Unexpected bootstrap version resource")
    major, minor, patch = map(int, version.split("."))
    if not all(0 <= part <= 65535 for part in (major, minor, patch)):
        raise ValueError("Invalid Windows version")
    ms, ls = major << 16 | minor, patch << 16
    struct.pack_into("<4I", fixed, 8, ms, ls, ms, ls)
    fields = {
        "CompanyName": "Tenth Son",
        "FileDescription": PRODUCT,
        "ProductName": PRODUCT,
        "InternalName": PRODUCT,
        "OriginalFilename": PRODUCT + ".exe",
        "FileVersion": version,
        "ProductVersion": version,
        "LegalCopyright": "Unreal Engine bootstrap copyright Epic Games, Inc. All rights reserved.",
    }
    strings = block("040904b0", children=[block(k, v) for k, v in fields.items()])
    translation = block("Translation", struct.pack("<HH", LANGUAGE, 1200))
    return bytes(block("VS_VERSION_INFO", fixed, [
        block("StringFileInfo", children=[strings]),
        block("VarFileInfo", children=[translation]),
    ]))


def stamp(path, version):
    if path.is_symlink() or path.name not in (PRODUCT + ".exe", "LiveEventTest.exe"):
        raise ValueError(f"Expected a staged root launcher, got {path}")
    old, target, arguments = read_launcher(path)
    if not re.fullmatch(r"LiveEventTest\\Binaries\\Win64\\LiveEventTest(?:-Win64-Shipping)?\.exe\0",
                        target.decode("utf-16le")):
        raise ValueError(f"Unrecognized bootstrap target in {path}")
    info = version_info(old, version)
    if old == info:
        return

    # Only update RT_VERSION. Keep Unreal's launch path, arguments, icons and manifest.
    with tempfile.TemporaryDirectory(dir=path.parent) as folder:
        copy = Path(folder) / path.name
        shutil.copyfile(path, copy)
        handle = checked(begin(str(copy), False))
        try:
            checked(update(handle, RT_VERSION, 1, LANGUAGE, info, len(info)))
        except Exception:
            finish(handle, True)
            raise
        checked(finish(handle, False))
        if read_launcher(copy) != (info, target, arguments):
            raise ValueError(f"Failed to verify stamped launcher for {path}")
        copy.replace(path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("launchers", type=Path, nargs="+")
    release = Path(__file__).with_name("version.txt").read_text("utf-8-sig").strip()
    for launcher in parser.parse_args().launchers:
        stamp(launcher.absolute(), release)
        print(f"{PRODUCT} {release} - {launcher}")
