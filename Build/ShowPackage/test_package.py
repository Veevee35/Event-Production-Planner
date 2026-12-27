"""Round trip a real, synthetic practice room with assets and reject corrupt input."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def test(tool):
    def call(*args,ok=True):
        result=subprocess.run([tool,*args],timeout=30,capture_output=True,creationflags=subprocess.CREATE_NO_WINDOW)
        assert (result.returncode==0)==ok,result.stderr
    room=Path('Saved/GeneratedPractice/FOH-Cable-Practice.tsav').resolve()
    assert room.is_file()
    with tempfile.TemporaryDirectory() as d:
        root=Path(d)
        book=root/'Transfer.json'
        book.write_text(json.dumps(dict(format='tsav-transfer-1',show=dict(name='Practice',project=room.name),cues=[])))
        assets=root/'Materials'
        assets.mkdir()
        for name in ('Models/Stage.obj','Models/Stage.tsavmodel','Media/Film.mov','Office/Run of show.pdf'):
            file=assets/name
            file.parent.mkdir(exist_ok=True)
            file.write_bytes((name.encode()+b'\0')*30000)
        archive=root/'Tour.zip'
        dest=root/'Copy'
        call('--make',book,room,assets,archive)
        call('--verify',archive)
        call('--extract',archive,dest)
        assert (dest/'Room'/room.name).read_bytes()==room.read_bytes()
        assert (dest/'Booking.json').read_bytes()==book.read_bytes()
        for f in assets.rglob('*'):
            if f.is_file():
                assert (dest/'Assets'/f.relative_to(assets)).read_bytes()==f.read_bytes()
        call('--extract',archive,dest,ok=False)
        call('--make',book,room,assets,archive,ok=False)
        for i,bad in enumerate(('Assets/../outside.txt','Assets/driver.exe','Assets/photo.png','Assets/PRN.txt','Assets/a.txt:alt.txt')):
            fixture=root/('Invalid%d.zip'%i)
            with zipfile.ZipFile(archive) as src,zipfile.ZipFile(fixture,'w') as out:
                data=json.loads(src.read('Manifest.json'))
                for name in data:
                    out.writestr(name,src.read(name))
                out.writestr(bad,'data')
                data[bad]=hashlib.sha256(b'changed' if i==2 else b'data').hexdigest().upper()
                out.writestr('Manifest.json',json.dumps(data))
            call('--extract',fixture,root/'Rejected',ok=False)
            assert not (root/'Rejected').exists() and not (root/'outside.txt').exists()
        print('Verified package content, no overwrite, damaged asset, traversal and unsupported entries.')


if __name__=='__main__':
    test(sys.argv[1])
