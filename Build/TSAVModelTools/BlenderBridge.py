# Copyright TSAV. All Rights Reserved.
"""Optional geometry conversion inside an isolated, factory-default Blender process."""
from pathlib import Path
from struct import pack
import sys
import bpy

source, target = map(Path, sys.argv[sys.argv.index('--') + 1:])
ext = source.suffix.lower()
bpy.ops.wm.read_factory_settings(use_empty=True)
if ext == '.blend':
    status = bpy.ops.wm.open_mainfile(filepath=str(source), load_ui=False, use_scripts=False)
elif ext == '.fbx':
    if 'fbx_import' in dir(bpy.ops.wm):
        status = bpy.ops.wm.fbx_import(filepath=str(source))
    else:
        status = bpy.ops.import_scene.fbx(filepath=str(source))
elif ext == '.ply':
    status = bpy.ops.wm.ply_import(filepath=str(source))
elif ext == '.abc':
    status = bpy.ops.wm.alembic_import(filepath=str(source), as_background_job=False)
else:
    status = bpy.ops.wm.usd_import(filepath=str(source))

if 'FINISHED' not in status:
    raise ValueError('Blender could not load this file.')

def channel(x):
    return round(255 * (min(1.0, max(0.0, x)) ** (1 / 2.2)))

def appearance(slot):
    m = slot.material
    if m is None:
        return (169, 175, 182, 255)
    rgb = m.diffuse_color
    if m.node_tree:
        for node in m.node_tree.nodes:
            if node.type == 'BSDF_PRINCIPLED':
                rgb = node.inputs['Base Color'].default_value
                break
    return (*map(channel, rgb[:3]), 255)

count = 0
scale = bpy.context.scene.unit_settings.scale_length
with target.open('xb') as stream:
    stream.write(pack('<4sIfI', b'TSM1', 0, 100.0, 0))
    for item in bpy.context.evaluated_depsgraph_get().object_instances:
        obj = item.object
        if not item.show_self or obj.hide_render or obj.type not in ('MESH', 'CURVE', 'FONT', 'SURFACE'):
            continue
        colors = [appearance(slot) for slot in obj.material_slots]
        mesh = obj.to_mesh()
        if not mesh:
            continue
        try:
            mesh.calc_loop_triangles()
            count += len(mesh.loop_triangles)
            if count > 500000:
                raise ValueError('Reduce this scene to at most 500,000 triangles.')
            transform = item.matrix_world.copy()
            for face in mesh.loop_triangles:
                tint = colors[face.material_index] if face.material_index < len(colors) else (169, 175, 182, 255)
                coords = [x * scale for i in face.vertices for x in transform @ mesh.vertices[i].co]
                stream.write(pack('<9f4B', *coords, *tint))
        finally:
            obj.to_mesh_clear()
    if not count:
        raise ValueError('No visible mesh faces found.')
    stream.seek(4)
    stream.write(pack('<I', count))

