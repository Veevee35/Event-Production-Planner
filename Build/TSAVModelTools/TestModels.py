"""Exercise the Windows converter or pass a portable apphost path to test the shared formats."""
import base64
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

portable = len(sys.argv) == 2
tool = Path(sys.argv[1]).resolve() if portable else Path(__file__).resolve().with_name('TSAVSketchUp.exe')
start = None
if os.name == 'nt':
    programs = Path(os.environ['ProgramFiles'])
    start = subprocess.STARTUPINFO()
    start.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    start.wShowWindow = 0

def run(file, success=True):
    output = root / (file.name + '.tsm')
    if output.exists():
        output.unlink()
    result = subprocess.run([tool, file, output], capture_output=True, startupinfo=start, timeout=210)
    if not success:
        assert result.returncode != 0, result
        print('Rejected', file.name)
        return
    assert result.returncode == 0, (file, result)
    data = output.read_bytes()
    magic, count, unit, up = struct.unpack_from('<4sIfI', data)
    assert magic == b'TSM1' and count > 0 and len(data) == 16 + count * 40
    print('Read', file.name, count, 'triangles')
    return count, round(unit, 4), up, struct.unpack_from('<9f4B', data, 16)

def native_tests():
    (root/'paint.mtl').write_text('newmtl red\nKd 1 0 0\n', encoding='utf-8')
    obj = root/'Hôtel test.obj'
    obj.write_text('mtllib paint.mtl\nusemtl red\nv 0 0 0\nv 0 1 0\nv 1 1 1\nv 1 0 1\nf -4/1/1 -3 -2 -1\n', encoding='utf-8')
    n, units, up, tri = run(obj)
    assert (n, units, up) == (2, 1, 0) and tri[-4:] == (255, 0, 0, 255)
    xyz = [0,0,0, 0,1,0, 1,1,1]
    stl = root/'binary.stl'
    stl.write_bytes(struct.pack('<80sI12fH', b'solid', 1, 0,0,1,*xyz,0))
    assert run(stl)[:3] == (1, .1, 0)
    stl = root/'ascii.stl'
    stl.write_text('solid test\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 0 1 0\nvertex 1 1 1\nendloop\nendfacet\nendsolid')
    assert run(stl)[:3] == (1, .1, 0)
    mesh = struct.pack('<9f3H', *xyz,0,1,2)
    model = {
        'asset': {'version':'2.0'},
        'nodes': [{'translation':[1,2,3], 'children':[1]}, {'mesh':0,'scale':[2,2,2]}],
        'scenes': [{'nodes':[0]}],
        'meshes': [{'primitives':[{'attributes':{'POSITION':0},'indices':1}]}],
        'buffers': [{'byteLength':len(mesh)}],
        'bufferViews':[{'buffer':0,'byteLength':36},{'buffer':0,'byteLength':6,'byteOffset':36}],
        'accessors':[{'bufferView':0,'componentType':5126,'count':3,'type':'VEC3'},
                     {'bufferView':1,'componentType':5123,'count':3,'type':'SCALAR'}]
    }
    glb = root/'test.glb'
    doc = json.dumps(model).encode()
    doc += b' ' * (-len(doc) % 4)
    padded = mesh + b'\0' * (-len(mesh) % 4)
    glb.write_bytes(struct.pack('<4sIII4s', b'glTF',2,28+len(doc)+len(padded),len(doc),b'JSON')+doc+
                    struct.pack('<I4s',len(padded),b'BIN\0')+padded)
    expected = run(glb)
    assert expected[:3] == (1, 100, 1) and expected[3][:9] == (1,2,3, 1,4,3, 3,4,5)
    gltf = root/'test.gltf'
    (root/'payload.bin').write_bytes(mesh)
    for uri in ('payload.bin', 'data:application/octet-stream;base64,'+base64.b64encode(mesh).decode()):
        model['buffers'][0]['uri'] = uri
        gltf.write_text(json.dumps(model))
        assert run(gltf) == expected
    model['buffers'][0]['uri'] = '../unexpected.bin'
    gltf.write_text(json.dumps(model))
    run(gltf, False)
    obj.write_text('v 0 1 2\nf 1 2 3')
    run(obj, False)

def installed_tests():
    templates = sorted((programs/'SketchUp').glob('SketchUp 20*/Resources/*/Templates/Temp01a*.skp'))
    if templates:
        assert run(templates[-1])[1:3] == (2.54, 0)
    else:
        print('No SKP fixture installed')
    bins = sorted((programs/'Blender Foundation').glob('Blender */blender.exe'))
    if not bins:
        print('No Blender installed')
        return
    blender = bins[-1]
    sample = root/'simple.ply'
    sample.write_text('ply\nformat ascii 1.0\nelement vertex 3\nproperty float x\nproperty float y\nproperty float z\n'
                      'element face 1\nproperty list uchar int vertex_indices\nend_header\n0 0 0\n0 1 0\n0 1 1\n3 0 1 2\n')
    assert run(sample)[:3] == (1, 100, 0)
    export = root/'export.py'
    export.write_text("""import bpy, sys
from pathlib import Path
d = Path(sys.argv[-1])
bpy.ops.wm.save_as_mainfile(filepath=str(d/'cube.blend'))
bpy.ops.export_scene.fbx(filepath=str(d/'cube.fbx'))
bpy.ops.wm.usd_export(filepath=str(d/'cube.usda'))
bpy.ops.wm.alembic_export(filepath=str(d/'cube.abc'),start=1,end=1,as_background_job=False)
""")
    subprocess.run([blender, '--factory-startup','--background','--disable-autoexec','--python-exit-code','1',
                    '--python', export, '--', root], startupinfo=start, check=True, timeout=100)
    for ext in ('blend','fbx','usda','abc'):
        assert run(root/('cube.'+ext))[:3] == (12, 100, 0)

if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='TSAV models ') as folder:
        root = Path(folder)
        native_tests()
        if not portable and os.name == 'nt':
            installed_tests()
        print('TSAV_MODELS_PASS')

