"""Extract lens faces for repeated, parallel emitters from the imported GDTF set.

Run after rebuilding the catalog. The default input is the project's original
GDTF staging directory. UE strips the original import data from cooked builds.
"""
import argparse
import json
import math
from pathlib import Path
import re
import xml.etree.ElementTree as ET
from zipfile import BadZipFile, ZipFile


PLUGIN = Path(__file__).resolve().parents[1]
PROJECT = PLUGIN.parents[1]
IDENTITY = [[int(i == j) for j in range(4)] for i in range(4)]


def transform(node):
    rows = re.findall(r"\{([^{}]+)\}", node.get("Position", ""))
    if len(rows) != 4:
        return IDENTITY
    return [[float(n) for n in row.split(",")] for row in rows]


def mul(a, b):
    return [[sum(a[r][k]*b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def extract(fixture):
    mode = fixture.find("DMXModes/DMXMode")
    if mode is None:
        return
    roots = {n.get("Name"): n for n in fixture.find("Geometries") or ()}
    root = roots.get(mode.get("Geometry"))
    if root is None:
        return
    models = {n.get("Name"): n for n in fixture.findall("Models/Model")}
    # A fixture already inherits its pan and tilt transforms. Store only the
    # positions below the last such axis, including nested references.
    axes = {}
    for channel in mode.findall("DMXChannels/DMXChannel"):
        logical = channel.find("LogicalChannel")
        if logical is not None and logical.get("Attribute") in ("Pan", "Tilt"):
            axes[logical.get("Attribute")] = channel.get("Geometry")
    # Some profiles bind both logical controls to their shared beam rather
    # than the two distinct joints controlling it. Traverse the actual pivots.
    physical_axes = [n for n in root.iter("Axis") if n.get("Name")]
    if axes.get("Pan") and axes.get("Pan") == axes.get("Tilt") and len(physical_axes) >= 2:
        axes = {"Pan": physical_axes[0].get("Name"), "Tilt": physical_axes[1].get("Name")}
    origin = axes.get("Tilt", axes.get("Pan", root.get("Name")))
    origin_node = next((n for n in root.iter() if n.get("Name") == origin), root)
    result = {"mode": mode.get("Name")}
    # Some bulbs have only a translucent shell on a Beam node. Keep its
    # actual diameter and height so we can light an opaque inner diffuser.
    single = root.find("Beam")
    if not root.get("Model") and single is not None and single.get("Model") in models and len(list(root.iter("Beam"))) == 1:
        part = models[single.get("Model")]
        size = [round(float(part.get(dim, "0")) * 100, 4) for dim in ("Length","Width","Height")]
        if 0 < min(size) and max(size) < 50 and size[2] > max(size[0:2]):
            result["diffuser"] = size
    # The old catalog resolved only top-level axes. Retain local positions
    # and dimensions for nested axes so they can be restored in a cooked app.
    parents = {child: node for node in root.iter() for child in node}
    pan = next((n for n in root.iter() if n.get("Name") == axes.get("Pan")), None) if "Pan" in axes else None
    tilt = next((n for n in root.iter() if n.get("Name") == axes.get("Tilt")), None) if "Tilt" in axes else None
    # Sibling motors are not an articulated pan-tilt chain.
    if tilt is not None and pan is not None and tilt not in pan.iter():
        pan = parents.get(tilt)
    if tilt is not None:
        beam = tilt.find("Beam")
        if beam is not None:
            location = [round(row[3]*100, 4) for row in transform(beam)[:3]]
            if any(location) and all(abs(value) <= 500 for value in location):
                result["beam"] = location
    for role, node in (("base",root), ("yoke",pan), ("head",tilt)):
        if node is None:
            continue
        model = models.get(node.get("Model"))
        if model is not None:
            size = [round(float(model.get(dim, "0")) * 100, 4) for dim in ("Length","Width","Height")]
            if all(.001 <= value <= 500 for value in size):
                result[role] = size
        if role != "base":
            matrix = transform(node)
            parent = parents.get(node)
            while parent is not None and parent is not root and parent is not pan:
                matrix = mul(transform(parent), matrix)
                parent = parents.get(parent)
            position = [round(matrix[i][3]*100, 4) for i in range(3)]
            if all(abs(value) <= 500 for value in position):
                result[role+"Pivot"] = position
    faces = {}
    budget = 4096
    # Some fixed bars and nested strobe panels describe parallel pixels
    # pointing up from a common mounting plane. Convert the entire bank
    # together, keeping the pixel spacing and dropping the shared parent
    # apertures. A mix of orientations still needs separate optical axes.
    direct = root.findall("Beam")
    reverse_bank = (not axes and "base" in result and len(direct) > 1
                    and all(transform(n)[2][2] < -.995 for n in direct)
                    and all(transform(n)[2][2] > .995 for n in root.findall(".//Beam/Beam")))

    def visit(node, matrix, depth=0):
        nonlocal budget
        budget -= 1
        if depth > 16 or budget < 0 or len(faces) > 512:
            return
        if node.tag == "GeometryReference":
            target = roots.get(node.get("Geometry"))
            if target is not None:
                visit(target, matrix, depth+1)
        elif node.tag == "Beam":
            # Preserve a physical aperture size even if the imported asset
            # omitted its lens mesh. Controllers and mounting hardware have
            # no luminous Beam and must not acquire a decorative optic.
            model = models.get(node.get("Model"))
            diameter = float(node.get("BeamRadius", "0")) * 2
            width = float(model.get("Length", "0")) if model is not None else 0
            height = float(model.get("Width", "0")) if model is not None else 0
            if "aperture" not in result and float(node.get("LuminousFlux", "0")) > 0 and node.get("BeamType") != "None":
                aperture = [round((diameter or dim) * 100, 3) for dim in (width, height)]
                if all(.05 <= length <= 100 for length in aperture):
                    result["aperture"] = [*aperture, .15]
            # A shared logical beam may own the next physical aperture.
            # Compose each nested translation just like a geometry node.
            for child in node.findall("Beam"):
                visit(child, mul(matrix, transform(child)), depth+1)
            if reverse_bank and node.find("Beam") is not None:
                return
            # Fanned and opposing heads need separate optical axes. Retain
            # the existing authored lens in those cases.
            body = result.get("base")
            # A strip of Glow pixels may be exported on local +Z. Fit a
            # simple backer to the measured strip and preserve each pixel's
            # distance along the bar in the preview's local -Z frame.
            strip = (node.get("BeamType") == "Glow" and matrix[2][2] < -.995
                     and body and body[0] > 20 * max(body[1:]) and not axes)
            if matrix[2][2] < .995 and not strip and not reverse_bank:
                return
            x, y, z = (round(matrix[i][3]*100, 3) for i in range(3))
            if strip:
                result["pixelStrip"] = True
                y, z = 0, -body[2]
            rx, ry = (round((size or diameter)*50, 3) for size in (width, height))
            rect = node.get("BeamType") == "Rectangle" or (model is not None and model.get("PrimitiveType") == "Cube")
            if reverse_bank and model is not None and model.get("PrimitiveType") == "Cylinder":
                rx = ry = min(rx, ry)
            if all(math.isfinite(n) and abs(n) <= 500 for n in (x,y,z)) and .025 < rx < 100 and .025 < ry < 100:
                # A shared aperture may have several superposed virtual
                # emitters. Keep the frontmost one in each XY location.
                key = (x, y)
                if key not in faces or z < faces[key][2]:
                    faces[key] = [x,y,z,rx,ry,int(rect)]
        else:
            for child in node:
                if child.tag in ("Geometry", "Axis", "GeometryReference", "FilterBeam", "Beam"):
                    visit(child, mul(matrix, transform(child)), depth+1)

    visit(origin_node, IDENTITY)
    if budget > 0 and 2 <= len(faces) <= 512:
        if reverse_bank:
            body = result["base"]
            cx, cy, cz = [(min(values) + max(values)) / 2 for values in zip(*faces.values())][:3]
            if any(abs(z-cz) > .1 or abs(x-cx)+rx > body[0]/2+.5 or abs(y-cy)+ry > body[1]/2+.5
                   for x,y,z,rx,ry,_ in faces.values()):
                return result
            result["pixelStrip"] = True
            for face in faces.values():
                face[:3] = [round(face[0]-cx, 3), round(cy-face[1], 3), -body[2]]
        # BeamRadius can include the spill around an aperture. Keep adjacent
        # luminous faces separate, including tightly packed rectangular cells.
        lenses = []
        for x,y,z,rx,ry,rect in faces.values():
            scale = 1
            for xx,yy,zz,a,b,_ in faces.values():
                if (x,y) == (xx,yy) or abs(z-zz) > .5:
                    continue
                h, v = abs(x-xx)/(rx+a), abs(y-yy)/(ry+b)
                scale = min(scale, (max(h,v) if rect else math.hypot(h,v)) * .97)
            if min(rx,ry) * scale >= .025:
                lenses.append([x,y,z,round(rx*scale,3),round(ry*scale,3),rect])
        if len(lenses) > 1:
            result["lenses"] = lenses
    return result if len(result) > 1 else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?", default=PROJECT / "Saved/GDTF_Import")
    source = parser.parse_args().source
    layouts = {}
    profiles = sorted(source.glob("*.gdtf"))
    if not profiles:
        raise SystemExit("No GDTF profiles found")
    for profile in profiles:
        name = re.sub(r"[^A-Za-z0-9]+", "_", profile.stem).strip("_")
        try:
            with ZipFile(profile) as archive:
                fixture = ET.fromstring(archive.read("description.xml")).find("FixtureType")
            layout = extract(fixture)
        except (KeyError, ValueError, ET.ParseError, IndexError, BadZipFile) as error:
            print(f"Retaining the catalog fallback for {name}: {error}")
            continue
        if layout:
            layouts[name] = layout
    output = PLUGIN / "Content/FixtureLayouts/Emitters.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(layouts, separators=(",", ":")), encoding="utf-8")
    arrays = [p["lenses"] for p in layouts.values() if "lenses" in p]
    print(f"{len(profiles)} source profiles, {len(layouts)} layouts, {len(arrays)} arrays, {sum(map(len, arrays))} lens faces")


if __name__ == "__main__":
    main()
