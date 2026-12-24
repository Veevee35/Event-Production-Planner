"""Build a native, per-user Windows Installer database with embedded cabinet.
Use Python 3.10 x64 on Windows. Run stage.py on a clean Shipping build first.
"""
import json,uuid,hashlib,struct,os,re,ctypes as c
from pathlib import Path
import msilib as m
from msilib import schema,sequence,text
from upgrade_guard import build_guard

if not __debug__:
    raise RuntimeError("Release checks require Python without -O")
repo=Path(__file__).resolve().parents[2]
root=Path(os.environ.get('TSAV_RELEASE_WORK',repo/'Saved/WindowsRelease')).resolve()
name='Event Production Planner'
version=Path(__file__).with_name('version.txt').read_text(encoding='utf-8-sig').strip()
if not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+',version) or any(
        int(v)>limit for v,limit in zip(version.split('.'),(255,255,65535))):
    raise ValueError('Expected a three-part MSI product version')
stage=root/'Stage'/version
release=root/'Release'/version
release.mkdir(exist_ok=True,parents=True)
vendor='Tenth Son'
# Every release from 5.9.1 shares the same per-user family. Only the product
# code changes with the version. Windows Installer generates a new package ID.
family=uuid.UUID('37d85582-8d26-47bc-8053-965a27230a71')
def guid(val): return '{'+str(val).upper()+'}'
def stable(key): return guid(uuid.uuid5(family,key.lower()))
def ident(key): return 'D'+hashlib.sha256(key.encode()).hexdigest()[:20]
assert m.AMD64, 'Use x64 Python'
file=release/('Event-Production-Planner-'+version+'-Win64.msi')
if file.exists():raise FileExistsError(file)
data=json.loads((stage/'manifest.json').read_text(encoding='utf8'))
cab=stage/'Runtime.cab'
assert cab.stat().st_size>100000000
guard=build_guard(stage)
db=m.init_database(str(file),schema,name,stable('product-'+version),version,vendor)
def add(table,*records):m.add_data(db,table,records)
si=db.GetSummaryInformation(10)
si.SetProperty(m.PID_PAGECOUNT,500)
si.SetProperty(m.PID_TEMPLATE,'x64;1033')
si.SetProperty(m.PID_WORDCOUNT,10)
si.SetProperty(m.PID_APPNAME,'Event Production Planner Setup')
si.Persist()
add('Property',('UpgradeCode',guid(family)),('INSTALLLEVEL','1'),
    ('ARPPRODUCTICON','Planner.exe'),('ARPNOMODIFY','1'),
    ('ARPURLINFOABOUT','https://github.com/Veevee35/Event-Production-Planner'),
    ('ARPHELPLINK','https://github.com/Veevee35/Event-Production-Planner/issues'),
    ('DESKTOPSHORTCUT','1'),('DefaultUIFont','Normal'),
    ('SecureCustomProperties','OLDERFOUND;NEWERFOUND;DESKTOPSHORTCUT'))
# Earlier versions migrate their feature selection and are replaced. Later
# versions are detection-only. The same version goes to Repair / Uninstall.
add('Upgrade',(guid(family),None,version,None,1,None,'OLDERFOUND'),
    (guid(family),version,None,None,2,None,'NEWERFOUND'))
add('LaunchCondition',('Installed OR (VersionNT64 AND VersionNT >= 603)','This app requires 64-bit Windows with DirectX 12 and Shader Model 6.'),
    ('Installed OR NOT NEWERFOUND','A newer version of [ProductName] is already installed.'))
m.add_tables(db,text)
add('Binary',('UpgradeGuard',m.Binary(str(guard))))
add('CustomAction',('CheckPlannerClosed',1,'UpgradeGuard','CheckPlannerClosed'))
# The UE runtime can change while keeping the same engine file version. Apply
# Repair's overwrite policy to the new product's private payload before costing.
# REINSTALL itself stays unset so Windows still installs new components.
add('CustomAction',('ReplaceUpgradeFiles',51,'REINSTALLMODE','amus'))
for t in sequence.tables:
    rows=list(getattr(sequence,t))
    if t in ['InstallUISequence','InstallExecuteSequence']:
        # Detect downgrades before validating launch conditions. Remove the old
        # package inside the transaction, before writing any new program files.
        rows=[(key,cond,{'RemoveExistingProducts':1501,'LaunchConditions':250}.get(key,num)) for key,cond,num in rows]
        rows.append(('ReplaceUpgradeFiles','NOT Installed AND OLDERFOUND AND NOT REMOVE',300))
        # Resolve INSTALLDIR first. Repeat before InstallValidate for silent
        # upgrades and for an app reopened while setup was on screen.
        rows.append(('CheckPlannerClosed','NOT Installed AND OLDERFOUND',
                     1010 if t=='InstallUISequence' else 1399))
    if t=='InstallUISequence':
        rows.extend([('Welcome','NOT Installed AND NOT REMOVE AND NOT OLDERFOUND',975),
                     ('Upgrade','NOT Installed AND NOT REMOVE AND OLDERFOUND',976),
                     ('Maintenance','Installed AND NOT REMOVE AND NOT REINSTALL AND NOT UPGRADINGPRODUCTCODE',1180),
                     ('Progress','1',1280)])
    add(t,*rows)
add('Directory',('TARGETDIR',None,'SourceDir'),
    ('LocalAppDataFolder','TARGETDIR','.'),
    ('ProgramMenuFolder','TARGETDIR','.'),
    ('DesktopFolder','TARGETDIR','.'),
    ('UserPrograms','LocalAppDataFolder','Programs'),
    ('VendorDir','UserPrograms','TENTHS~1|Tenth Son'),
    ('INSTALLDIR','VendorDir','EVENTP~1|Event Production Planner'),
    ('MenuDir','ProgramMenuFolder','TENTHS~1|Tenth Son'))
add('Feature',('Planner',None,name,'Windows x64 application, runtime, planner, catalogs and user guide.',1,1,'INSTALLDIR',0))
add('Icon',('Planner.exe',m.Binary(str(stage/'Planner.ico'))))
# Windows Installer uses the first ICO directory entry for an unsized Icon
# control. Keep the complete shell icon above, but give setup a single
# high-resolution resource. Copy the original PNG stream byte for byte.
def setup_resource(source, pixels):
    raw=source.read_bytes()
    reserved,kind,count=struct.unpack_from('<HHH',raw)
    if (reserved,kind)!=(0,1):
        raise ValueError('Expected an ICO resource')
    for index in range(count):
        entry=6+16*index
        w,h,_,_,_,bits,size,offset=struct.unpack_from('<BBBBHHII',raw,entry)
        if (w,h,bits)!=(pixels,pixels,32):
            continue
        image=raw[offset:offset+size]
        if len(image)!=size or not image.startswith(b'\x89PNG\r\n\x1a\n') or struct.unpack_from('>II',image,16)!=(pixels,pixels):
            raise ValueError('Invalid setup icon resource')
        return struct.pack('<HHH',0,1,1)+raw[entry:entry+12]+struct.pack('<I',22)+image
    raise ValueError(f'Missing {pixels}px setup icon in {source}')
logo=stage/'SetupLogo.ico'
logo.write_bytes(setup_resource(stage/'Planner.ico',128))
add('Binary',('Logo',m.Binary(str(logo))))
reg=r'Software\Tenth Son\Event Production Planner\Installer'
def component(key,directory,condition=None):
    mark='K'+key
    add('Component',(key,stable('component-'+key),directory,260,condition,mark))
    add('FeatureComponents',('Planner',key))
    add('Registry',(mark,1,reg,key,'[ProductVersion]',key))
def cleanup(key,directory):
    add('RemoveFile',('RM'+directory,key,None,directory,2))
# Use invariant directory IDs, including for future upgrades and repairs.
dirs={'':'INSTALLDIR'}
for item in data:
    parts=item['path'].split('/')[:-1]
    for i in range(len(parts)):
        path='/'.join(parts[:i+1])
        if path in dirs:continue
        parent='/'.join(parts[:i])
        did=ident(path)
        dirs[path]=did
        add('Directory',(did,dirs[parent],'D%07d|%s'%(len(dirs),parts[i])))
for key,did in dirs.items():
    component('C'+did,did)
    cleanup('C'+did,did)
cleanup('CINSTALLDIR','VendorDir')
def file_version(path):
    if path.suffix.lower() not in ('.exe','.dll'): return None
    buf=c.create_unicode_buffer(64)
    result=c.windll.msi.MsiGetFileVersionW(str(path),buf,c.byref(c.c_uint32(len(buf))),None,None)
    if result==1006: return None  # ERROR_FILE_INVALID, no version resource
    if result: raise OSError(result,str(path))
    return buf.value or None
for i,item in enumerate(data,1):
    folder,_,basename=item['path'].rpartition('/')
    safe='P%07d'%i
    if '.' in basename and basename.rsplit('.',1)[1].isalnum():
        safe+='.'+basename.rsplit('.',1)[1].upper()[:3]
    add('File',(item['id'],'C'+dirs[folder],safe+'|'+basename,item['size'],
                file_version(stage/'Payload'/item['path']),None,512,i))
ids={i['path']:i['id'] for i in data}
assert len(ids)==len(data)
component('Menu','MenuDir')
component('Desktop','DesktopFolder','DESKTOPSHORTCUT=\"1\"')
cleanup('Menu','MenuDir')
add('Registry',('InstallLocation',1,reg,'InstallLocation','[INSTALLDIR]','CINSTALLDIR'))
for key,directory,comp in [('PlannerMenu','MenuDir','Menu'),('PlannerDesktop','DesktopFolder','Desktop')]:
    add('Shortcut',(key,directory,'EVENTP~1|'+name,comp,'[#'+ids[name+'.exe']+']',None,'Open '+name,None,'Planner.exe',0,1,'INSTALLDIR'))
add('Shortcut',('Guide','MenuDir','GUIDE~1|Event Production Planner Guide','Menu',
    '[#'+ids['Start-Here.html']+']',None,'Open the illustrated operator guide',None,'Planner.exe',0,1,'INSTALLDIR'))
add('TextStyle',('Normal','Segoe UI',9,0,0),('Heading','Segoe UI',14,0x603619,1),
    ('Caption','Segoe UI',9,0x8C5323,1),('Small','Segoe UI',8,0x614A35,0))
add('CheckBox',('DESKTOPSHORTCUT','1'))
def dialog(key,title,first,ok,cancel,flags=3):
    d=m.Dialog(db,key,50,50,358,204,flags,'[ProductName] Setup',first,ok,cancel)
    # 48 installer units give a 64 px box at 100% and 128 px at 200%.
    # The stage artwork already has whitespace above its truss.
    d.control('Logo','Icon',12,1,48,48,1,None,'Logo',None,None)
    d.text('Brand',70,12,278,12,3,r'{\Caption}[ProductName]     [ProductVersion]')
    d.text('Heading',70,26,280,24,3,r'{\Heading}'+title)
    d.line('Top',0,57,358,1)
    d.line('Bottom',0,163,358,1)
    return d
for key,action,title,intro,need in [
    ('Welcome','Install','Install [ProductName]',
     'Install the Windows app for your account. Setup adds the planner and its guide to the Start menu.',
     'Allow 2 GB of free space. Use a DirectX 12 graphics card with Shader Model 6 support. First launch may offer Microsoft prerequisites.'),
    ('Upgrade','Upgrade','Upgrade to [ProductVersion]',
     'An earlier version is installed. Save your work and close Event Production Planner, then choose Upgrade.',
     'Setup replaces the previous version automatically. Saved projects and imported models stay in your user profile.')]:
    d=dialog(key,title,action,action,'Cancel')
    d.text('Intro',17,66,326,30,3,intro)
    d.text('Need',17,99,326,28,3,r'{\Small}'+need)
    d.checkbox('Desktop',17,134,305,16,3,'DESKTOPSHORTCUT','Create a &desktop shortcut',action)
    d.pushbutton(action,202,173,69,20,3,'&'+action,'Cancel').event('EndDialog','Return')
    d.pushbutton('Cancel',278,173,66,20,3,'Cancel','Desktop').event('EndDialog','Exit')
d=dialog('Maintenance','Change your installation','Repair','Repair','Cancel')
d.text('Intro',18,69,321,62,3,'Repair missing or damaged program files, or uninstall [ProductName] from this account. Your saved projects and imported models stay in your user profile. Close the planner before continuing.')
btn=d.pushbutton('Repair',116,173,72,20,3,'&Repair','Remove')
btn.event('ReinstallMode','amus','1',1)
btn.event('Reinstall','ALL','1',2)
btn.event('EndDialog','Return','1',3)
btn=d.pushbutton('Remove',193,173,72,20,3,'&Uninstall','Cancel')
btn.event('Remove','ALL','1',1)
btn.event('EndDialog','Return','1',2)
d.pushbutton('Cancel',270,173,72,20,3,'Cancel','Repair').event('EndDialog','Exit')
d=dialog('Progress','Updating program files','Cancel',None,'Cancel',1)
d.text('Status',18,75,322,28,3,'Please wait while Windows updates [ProductName].').mapping('ActionText','Text')
d.control('ProgressBar','ProgressBar',18,106,322,13,65537,None,None,None,None).mapping('SetProgress','Progress')
d.pushbutton('Cancel',277,173,67,20,3,'Cancel','Cancel').event('EndDialog','Exit')
for key,title,body in [
    ('ExitDialog','Setup complete','Open Event Production Planner from the Start menu after installation. To view the illustrated guide, look under Tenth Son.'),
    ('FatalError','Setup could not finish','Close the planner, confirm you have enough free space and try again. Check Windows Installer messages for more details.'),
    ('UserExit','Setup canceled','You can run this installer again at any time.')]:
    d=dialog(key,title,'Finish','Finish','Finish')
    msg=d.text('Message',18,70,320,75,3,body)
    if key=='ExitDialog':
        msg.condition('Hide','REMOVE~="ALL"')
        d.text('Uninstalled',18,70,320,75,2,'The planner was removed. Your saved projects and models were kept.').condition('Show','REMOVE~="ALL"')
    d.pushbutton('Finish',276,173,68,20,3,'&Finish','Finish').event('EndDialog','Return')
add('Media',(1,len(data),None,'#Runtime.cab',None,None))
m.add_stream(db,'Runtime.cab',str(cab))
db.Commit()
del si,db
print('Created',file,file.stat().st_size)

