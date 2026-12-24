"""Check the new MSI and, optionally, its upgrade path from earlier releases.

Usage: python verify.py [new.msi [previous.msi ...]]
No product is installed. Only publish the SHA-256 file after every check passes.
"""
from pathlib import Path
import sys,hashlib,json,msilib,ctypes as c,struct,os,subprocess,tempfile,uuid,re
if not __debug__:
    raise RuntimeError("Release checks require Python without -O")
repo=Path(__file__).resolve().parents[2]
root=Path(os.environ.get('TSAV_RELEASE_WORK',repo/'Saved/WindowsRelease')).resolve()
version=Path(__file__).with_name('version.txt').read_text(encoding='utf-8-sig').strip()
assert re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+',version)
stage=root/'Stage'/version
source=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else root/'Release'/version/f'Event-Production-Planner-{version}-Win64.msi'
assert source.is_file()
manifest=json.loads((stage/'manifest.json').read_text(encoding='utf8'))
db=msilib.OpenDatabase(str(source),msilib.MSIDBOPEN_READONLY)
def table(t,database=db):
    view=database.OpenView('SELECT * FROM '+t);view.Execute(None)
    rows=[]
    while r:=view.Fetch():rows.append([r.GetString(k+1) for k in range(r.GetFieldCount())])
    view.Close()
    return rows
def package_id(database):
    return database.GetSummaryInformation(0).GetProperty(msilib.PID_REVNUMBER)

props=dict(table('Property'))
family='{37D85582-8D26-47BC-8053-965A27230A71}'
assert props['ProductVersion']==version and props['UpgradeCode']==family
assert uuid.UUID(props['ProductCode'])==uuid.uuid5(uuid.UUID(family),'product-'+version)
assert not props.get('ALLUSERS') and props['ProductName']=='Event Production Planner'
assert {'OLDERFOUND','NEWERFOUND'} <= set(props['SecureCustomProperties'].split(';'))
assert sorted(table('Upgrade'))==sorted([
    [family,'',version,'','1','','OLDERFOUND'],
    [family,version,'','','2','','NEWERFOUND']])
assert 'Installed OR NOT NEWERFOUND' in dict(table('LaunchCondition'))
assert ['CheckPlannerClosed','1','UpgradeGuard','CheckPlannerClosed'] in table('CustomAction')
assert ['ReplaceUpgradeFiles','51','REINSTALLMODE','amus'] in table('CustomAction')
assert 'REINSTALL' not in props and 'REINSTALLMODE' not in props
assert all(not r[2] and r[4]=='2' for r in table('RemoveFile')), 'Only remove empty directories'
for previous_arg in sys.argv[2:]:
    previous=Path(previous_arg).resolve()
    assert previous!=source and previous.is_file()
    old=msilib.OpenDatabase(str(previous),msilib.MSIDBOPEN_READONLY)
    oldprops=dict(table('Property',old))
    assert oldprops['UpgradeCode']==family and not oldprops.get('ALLUSERS')
    assert oldprops['ProductCode']!=props['ProductCode'] and package_id(old)!=package_id(db)
    assert tuple(map(int,oldprops['ProductVersion'].split('.'))) < tuple(map(int,version.split('.')))
    for row in table('Directory',old):
        if row[0] in {'LocalAppDataFolder','UserPrograms','VendorDir','INSTALLDIR','MenuDir'}:
            assert row in table('Directory'),('Installation directory changed',row)
    print('Verified per-user upgrade metadata:',oldprops['ProductVersion'],'->',version)
    del old
dirs={k:(parent,n.split('|')[-1]) for k,parent,n in table('Directory')}
def folder(k):
    if k=='INSTALLDIR':return ''
    parent,name=dirs[k]
    return folder(parent)+name+'/'
comps={r[0]:r for r in table('Component')}
reg={r[0]:r for r in table('Registry')}
links=dict((r[1],r[0]) for r in table('FeatureComponents'))
for k,r in comps.items():
    assert r[5] in reg and reg[r[5]][5]==k and links[k]=='Planner'
files={}
for key,comp,filename,size,v,l,attr,order in table('File'):
    row=manifest[int(order)-1]
    path=folder(comps[comp][2])+filename.split('|')[-1]
    assert (path,int(size),key)==(row['path'],row['size'],row['id'])
    if path in ('Event Production Planner.exe','LiveEventTest.exe'):
        assert v==version+'.0',(path,v)
    if path.endswith('LiveEventTest-Win64-Shipping.exe'):
        assert v,(path,'Missing engine file version')
    files[key]=path
assert len(files)==len(manifest)==int(table('Media')[0][1])
for r in table('Shortcut'):
    assert r[3] in comps
    expected='Start-Here.html' if r[0]=='Guide' else 'Event Production Planner.exe'
    assert files[r[4][2:-1]]==expected and r[-1]=='INSTALLDIR'
    print('Shortcut OK',r[0],expected)
for table_name in ('InstallUISequence','InstallExecuteSequence'):
    rows=table(table_name)
    assert len(set(r[2] for r in rows))==len(rows)
    order={key:int(seq) for key,condition,seq in rows}
    conditions={key:condition for key,condition,seq in rows}
    assert order['FindRelatedProducts']<order['LaunchConditions']<order['CostFinalize']
    assert order['LaunchConditions']<order['ReplaceUpgradeFiles']<order['CostInitialize']
    assert conditions['ReplaceUpgradeFiles']=='NOT Installed AND OLDERFOUND AND NOT REMOVE'
    assert conditions['CheckPlannerClosed']=='NOT Installed AND OLDERFOUND'
    if table_name=='InstallExecuteSequence':
        assert order['CostFinalize']<order['CheckPlannerClosed']<order['InstallValidate']<order['InstallInitialize']
        assert order['InstallInitialize']<order['RemoveExistingProducts']<order['ProcessComponents']<order['InstallFiles']<order['InstallFinalize']
    else:
        assert order['CostFinalize']<order['CheckPlannerClosed']<order['Progress']<order['ExecuteAction']
        assert conditions['Welcome']=='NOT Installed AND NOT REMOVE AND NOT OLDERFOUND'
        assert conditions['Upgrade']=='NOT Installed AND NOT REMOVE AND OLDERFOUND'
        assert order['LaunchConditions']<order['Upgrade']<order['CostFinalize']
dialogs=table('Dialog')
assert {r[0] for r in dialogs}=={'Welcome','Upgrade','Progress','Maintenance','ExitDialog','FatalError','UserExit'}
for row in dialogs:
    dialog=row[0]
    controls=[r for r in table('Control') if r[0]==dialog]
    valid={r[1] for r in controls}
    assert all(key in valid for key in row[7:] if key)
    assert all(r[10] in valid for r in controls if r[10])
    fields={r[1]:r for r in controls}
    assert fields['Brand'][9]==r'{\Caption}[ProductName]     [ProductVersion]',dialog
    assert not any('PREVIS' in (r[9] or '').upper() for r in controls),dialog
    if dialog in ('Welcome','Upgrade'):
        assert fields['Desktop'][8]=='DESKTOPSHORTCUT'
        assert any(e[:4]==[dialog,row[8],'EndDialog','Return'] for e in table('ControlEvent'))
    logo=fields['Logo']
    assert logo[2]=='Icon' and logo[5:8]==['48','48','1'] and logo[9]=='Logo'
    assert int(logo[3])+int(logo[5])<min(int(fields[k][3]) for k in ['Brand','Heading'])
    assert int(logo[4])+int(logo[6])<int(fields['Top'][4])
print('All',len(files),'file paths, sizes and UI links verified')
msi=c.windll.msi
def embedded_sha256(package,query):
    # Read the actual MSI streams through the Windows Installer API.
    handles=[]
    def open_handle(fn,*args):
        handle=c.c_uint32()
        rc=fn(*args,c.byref(handle))
        assert rc==0,(fn,rc,query)
        handles.append(handle)
        return handle
    try:
        dbh=open_handle(msi.MsiOpenDatabaseW,str(package),None)
        view=open_handle(msi.MsiDatabaseOpenViewW,dbh,query)
        assert msi.MsiViewExecute(view,0)==0
        record=open_handle(msi.MsiViewFetch,view)
        buffer=c.create_string_buffer(1024*1024)
        sha=hashlib.sha256()
        while True:
            n=c.c_uint32(len(buffer))
            rc=msi.MsiRecordReadStream(record,1,buffer,c.byref(n))
            assert rc==0,(rc,query)
            if n.value==0: break
            sha.update(buffer[:n.value])
        return sha.digest()
    finally:
        for handle in reversed(handles): msi.MsiCloseHandle(handle)
shell=(stage/'Planner.ico').read_bytes()
setup=(stage/'SetupLogo.ico').read_bytes()
assert struct.unpack_from('<HHHBB',setup)==(0,1,1,128,128)
assert struct.unpack_from('<II',setup,14)==(len(setup)-22,22)
assert struct.unpack_from('>II',setup,38)==(128,128) and setup[22:] in shell
assert embedded_sha256(source,"SELECT `Data` FROM `Binary` WHERE `Name`='Logo'")==hashlib.sha256(setup).digest()
assert embedded_sha256(source,"SELECT `Data` FROM `Icon` WHERE `Name`='Planner.exe'")==hashlib.sha256(shell).digest()
guard=stage/'UpgradeGuard.dll'
assert embedded_sha256(source,"SELECT `Data` FROM `Binary` WHERE `Name`='UpgradeGuard'")==hashlib.sha256(guard.read_bytes()).digest()
print('Setup artwork verified in all seven dialogs. Original multi-size shell icon preserved.')
cab_query="SELECT `Data` FROM `_Streams` WHERE `Name`='Runtime.cab'"
cab_hash=embedded_sha256(source,cab_query)
cab=stage/'Runtime.cab'
with cab.open('rb') as f:
    staged=hashlib.sha256()
    for piece in iter(lambda:f.read(1024*1024),b''): staged.update(piece)
assert cab_hash==staged.digest()
with tempfile.TemporaryDirectory(dir=stage) as temp:
    # The cabinet above was matched against the actual MSI stream.
    subprocess.run([Path(os.environ['SystemRoot'])/'System32/expand.exe',cab,'-F:*',temp],
                   check=True,stdout=subprocess.DEVNULL)
    extracted=Path(temp)
    assert {f.name.lower() for f in extracted.iterdir()}=={k.lower() for k in files}
    for item in manifest:
        assert hashlib.sha256((extracted/item['id']).read_bytes()).hexdigest()==item['sha256'],item['path']
print('All embedded payload hashes verified')
def verify_guard(session):
    # Call the verified export with a real MSI session and a disposable target.
    # No installation, service dispatch, process termination or live app access.
    check=c.WinDLL(str(guard)).CheckPlannerClosed
    kernel=c.WinDLL('kernel32',use_last_error=True)
    kernel.CreateFileW.restype=c.c_void_p
    kernel.CloseHandle.argtypes=[c.c_void_p]
    with tempfile.TemporaryDirectory(dir=stage) as temp:
        assert msi.MsiSetTargetPathW(session,'INSTALLDIR',temp+'\\')==0
        assert check(session)==0
        for name in ('Event Production Planner.exe','LiveEventTest.exe',
                     'LiveEventTest/Binaries/Win64/LiveEventTest-Win64-Shipping.exe',
                     'LiveEventTest/Binaries/Win64/LiveEventTest.exe'):
            image=Path(temp)/name
            image.parent.mkdir(parents=True,exist_ok=True)
            image.write_bytes(b'test image')
            # Model a loaded executable by denying write sharing.
            handle=kernel.CreateFileW(str(image),0x80000000,1,None,3,0,None)
            if handle==c.c_void_p(-1).value:
                raise c.WinError(c.get_last_error())
            try:
                assert check(session)==1603,('Upgrade allowed with locked program',name)
            finally:
                kernel.CloseHandle(handle)
            assert check(session)==0 and image.read_bytes()==b'test image',name
    print('Upgrade check blocked each busy launcher and runtime, and passed after release.')

msi.MsiSetInternalUI(2,None)
def property_value(handle,name):
    value=c.create_unicode_buffer(256)
    assert msi.MsiGetPropertyW(handle,name,value,c.byref(c.c_uint32(len(value))))==0
    return value.value

def check_upgrade_policy(handle,upgrade):
    # Exercise the actual MSI condition and property action on a read-only
    # session. Never call ExecuteAction or install onto the build machine.
    previous_code=oldprops['ProductCode'] if len(sys.argv)>2 else '{'+str(uuid.uuid4()).upper()+'}'
    for installed,older,remove,expected in [
        ('','','',False), ('1',previous_code,'',False), ('',previous_code,'ALL',False),
        ('',previous_code if upgrade else '','',upgrade)
    ]:
        for name,value in [('Installed',installed),('OLDERFOUND',older),('REMOVE',remove)]:
            assert msi.MsiSetPropertyW(handle,name,value)==0
        result=msi.MsiEvaluateConditionW(handle,conditions['ReplaceUpgradeFiles'])
        assert result==int(expected),(installed,older,remove,result)
        if result:
            assert msi.MsiDoActionW(handle,'ReplaceUpgradeFiles')==0
        assert property_value(handle,'REINSTALLMODE')==('amus' if expected else '')
        assert not property_value(handle,'REINSTALL')

for desktop in ['1','0','']:
    h=c.c_uint32()
    assert msi.MsiOpenPackageExW(str(source),1,c.byref(h))==0
    try:
        assert msi.MsiSetPropertyW(h,'DESKTOPSHORTCUT',desktop)==0
        for a in ['FindRelatedProducts','LaunchConditions','CostInitialize','FileCost','CostFinalize']:
            if a=='CostInitialize': check_upgrade_policy(h,desktop!='')
            rc=msi.MsiDoActionW(h,a)
            assert rc==0,(a,rc)
        for k,end in [('INSTALLDIR','Programs\\Tenth Son\\Event Production Planner\\'),('MenuDir','Tenth Son\\'),('DesktopFolder','\\')]:
            q=c.create_unicode_buffer(1024);n=c.c_uint32(1024)
            assert msi.MsiGetTargetPathW(h,k,q,c.byref(n))==0 and q.value.endswith(end)
        for k in comps:
            before=c.c_int();after=c.c_int()
            assert msi.MsiGetComponentStateW(h,k,c.byref(before),c.byref(after))==0
            assert (after.value==3) == (k!='Desktop' or desktop=='1'),(desktop,k,before.value,after.value)
        print('Windows Installer costing and component selection passed. Desktop shortcut:',repr(desktop))
        if desktop=='1':
            verify_guard(h)
    finally:
        msi.MsiCloseHandle(h)
print('First-pass upgrade overwrite policy verified. Clean install, repair and removal unaffected.')
digest=hashlib.sha256(source.read_bytes()).hexdigest()
(source.parent/(source.name+'.sha256')).write_bytes((digest+'  '+source.name+'\n').encode('ascii'))
print('SHA256',digest)
