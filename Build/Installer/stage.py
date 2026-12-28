"""Stage only the clean UE Shipping runtime and redistributable prerequisites."""
import argparse, hashlib, json, os, re, shutil
from pathlib import Path
from msilib import FCICreate

if not __debug__:
    raise RuntimeError("Release checks require Python without -O")
repo=Path(__file__).resolve().parents[2]
here=Path(os.environ.get('TSAV_RELEASE_WORK',repo/'Saved/WindowsRelease')).resolve()
version=Path(__file__).with_name('version.txt').read_text(encoding='utf-8-sig').strip()
if not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+',version):
    raise ValueError('Expected an MSI version such as 5.9.3')
p=argparse.ArgumentParser()
p.add_argument('--windows',type=Path,default=here/'Shipping/Windows')
p.add_argument('--engine',type=Path,default=Path(os.environ.get('UE_ROOT','D:/UE_5.9'))/'Engine')
p.add_argument('--vc',type=Path,default=os.environ.get('TSAV_VC_REDIST'),
               help='Optional alternative to the engine VC++ x64 redistributable')
p.add_argument('--project',type=Path,default=repo)
a=p.parse_args()
source=a.windows.resolve()
output=here/'Stage'/version
payload=output/'Payload'
payload.mkdir(exist_ok=False,parents=True)
launcher='Event Production Planner.exe'
exe='LiveEventTest/Binaries/Win64/LiveEventTest-Win64-Shipping.exe'
required={launcher,exe,'LiveEventTest/Content/Paks/LiveEventTest-Windows.pak',
'LiveEventTest/Content/Paks/LiveEventTest-Windows.ucas','LiveEventTest/Content/Paks/LiveEventTest-Windows.utoc',
'ShowPlanner/index.html','ShowPlanner/app.js','ShowFixtures/Models.bin','ShowFixtures/Fixtures.json',
'ShowPlanner/WalkOn66.wav','ShowPlanner/WalkOn67.wav','Guide/Opening66.png',
'Guide/PixelMap.png','Guide/PortMap.png','Guide/Advanced67.png','Guide/Guests67.png','Guide/Stage67.png','Guide/Review67.png','Guide/Chase67.png','Guide/LightShow67.png','Guide/Switcher67.png',
'Guide/Patterns66.png','Guide/Ids66.png','Guide/Podium66.png','Guide/Processor66.png',
'ShowPlanner/desk.html','ShowPlanner/desk.js','ShowPlanner/desk.css','Guide/Calendar.png',
'ShowPlanner/beltpack.html','ShowPlanner/beltpack.js','ShowPlanner/live-ui.css','ShowPlanner/live-ui.js','ShowPlanner/production-tools.css','ShowPlanner/production-tools.js','ShowPlanner/collab.css','ShowPlanner/collab.js','ShowPlanner/engineering-tools.js','ShowPlanner/engineering-tools.css',
'ShowPlanner/channels.js','ShowPlanner/channel-audio.js','ShowPlanner/channels.css','ShowPlanner/desktop-mic.js',
'ShowPlanner/PlannerPackage.exe','ShowPlanner/PlannerMail.exe','ShowPlanner/team.js','ShowPlanner/team.css','ShowPlanner/field.js','ShowPlanner/jsQR.js',
'ShowPlanner/logistics.js','ShowPlanner/logistics.css','ShowPlanner/fieldtools.js','ShowPlanner/fieldtools.css',
'ShowPlanner/floor.js','ShowPlanner/floor.css',
'ShowPlanner/engineering.js','ShowPlanner/engineering.css','ShowPlanner/impact.js','ShowPlanner/impact.css',
'ShowPlanner/office.js','ShowPlanner/office.css','ShowPlanner/server.js','ShowPlanner/server.css','ShowServer/PlannerServer.zip','ShowServer/PlannerCrew.exe','ShowPlanner/rehearsal69.js',
'ShowPlanner/changesheets.js','ShowPlanner/changesheets.css','ShowPlanner/seals.js','ShowPlanner/seals.css',
'ShowPlanner/network.js','ShowPlanner/network.css','ShowPlanner/trace.js','ShowPlanner/trace.css',
'ShowPlanner/business.js','ShowPlanner/business.css','ShowPlanner/warehouse.js','ShowPlanner/warehouse.css',
'ShowPlanner/booking.js','ShowPlanner/booking.css','ShowPlanner/calendar.js','ShowPlanner/calendar.css',
'ShowFixtures/Fixtures.csv','ShowFixtures/OutputRanges.json','TSAVModelTools/TSAVSketchUp.exe',
'Start-Here.html','Guide/HouseLights.png','Guide/Scene-Stack-Practice.tsav','Guide/FOH-Cable-Practice.tsav','FixtureReview/Fixtures.html',
'Engine/Binaries/Win64/EpicWebHelper.exe'}
allowed={'Engine','LiveEventTest','ShowPlanner','ShowFixtures','ShowServer','TSAVModelTools','Guide','FixtureReview',
'NOTICES.txt','FirstEvent66.md','Workspace65.md','Comms65.md','Studio65.md','Broadcast65.md','Planning65.md','Intercom64.md','Hardware64.md','AV64.md','Company64.md','Reliability64.md','Intercom63.md','Caller63.md','Spatial63.md','Workflow63.md','Readiness63.md','Design62.md','Caller62.md','AV62.md','Intercom62.md','Purchasing62.md','Standalone.md','EngineeringTools.md','Scene-Stack.html','Light-Options.html','Start-Here.html','Audio-catalog.csv',launcher,'LiveEventTest.exe'}
for path in sorted(source.rglob('*')):
    rel=path.relative_to(source)
    if 'saved' in [v.lower() for v in rel.parts] or path.is_dir() or rel.parts[0] not in allowed: continue
    if rel.parts[0]=='ShowServer' and rel.as_posix() not in ('ShowServer/PlannerServer.zip','ShowServer/PlannerCrew.exe'):continue
    if path.is_symlink() or not path.resolve().is_relative_to(source): raise RuntimeError(rel)
    if path.suffix.lower() in {'.pdb','.cmd','.bat','.log','.dmp','.tsavmodel','.ps1','.key','.py','.cpp','.crt','.pem'}: raise RuntimeError(rel)
    if path.suffix.lower()=='.tsav' and rel.as_posix() not in required: raise RuntimeError(rel)
    dest=payload/rel
    dest.parent.mkdir(exist_ok=True,parents=True)
    if rel.name in {'Start-Here.html','Standalone.md','EngineeringTools.md'}:
        t=path.read_text(encoding='utf-8-sig')
        t=t.replace('Extract the whole Windows folder and double-click <strong>Event Production Planner.exe</strong>. Keep the folders beside it together.', 'Open <strong>Event Production Planner</strong> from the Start menu.')
        t=t.replace('Windows Development build','Windows '+version)
        t=re.sub(r'1\. Double-click \*\*Start-Event-Production-Planner\.cmd\*\*.*','1. Open **Event Production Planner** from the Start menu.',t)
        t=t.split('## Build and check')[0].rstrip()+'\n'
        assert '.cmd' not in t
        dest.write_text(t,encoding='utf-8')
    else: shutil.copy2(path,dest)

assert exe.replace('/','\\').encode('utf-16le') in (payload/launcher).read_bytes()
redist=payload/'Engine/Extras/Redist/en-us'
redist.mkdir(exist_ok=True,parents=True)
for name in ['GameInputRedist.msi','vc_redist.x64.exe']:
    original=a.vc if name=='vc_redist.x64.exe' and a.vc else a.engine/'Extras/Redist/en-us'/name
    shutil.copy2(original,redist/name)
notices=payload/'ThirdPartyNotices'
notices.mkdir(exist_ok=True)
for name in ['CEF3_Chromium_License.txt','Freetype2.14.1_License.TXT','NDI SDK_v6.license','oneTBB_LICENSE.txt','libOgg_v1.3.5.LICENSE.txt','OggVorbis1.2.0_License.txt','Opus_v1.5.LICENSE','madler_zlib_v1.3.1.license','libPNG_v1.6.44_License.txt','openssl_openssl_v3.4.1.license','Vulkan_License.txt','Vulkan Validation Layers_v1.3.250.1.LICENSE']:
    shutil.copy2(a.engine/'Source/ThirdParty/Licenses'/name,notices/name)
shutil.copy2(a.project/'Build/Windows/Application.ico',output/'Planner.ico')
files=sorted(v for v in payload.rglob('*') if v.is_file())
assert required <= {v.relative_to(payload).as_posix() for v in files}
manifest=[]
# Scan for local profile paths, plus optional confidential names supplied by the
# release operator. Never commit a project name or user identity to this script.
blocked=[str(Path.home()),Path.home().as_posix(),*os.environ.get('TSAV_PRIVATE_MARKERS','').split(';')]
patterns=[marker.encode(enc) for marker in blocked if marker
          for enc in ('utf-8','utf-16-le')]
for index,v in enumerate(files,1):
    key='F%04d'%index
    data=v.read_bytes()
    if any(pattern in data for pattern in patterns):
        raise RuntimeError(f'Review {v.relative_to(payload)} for private data')
    manifest.append({'path':v.relative_to(payload).as_posix(),'id':key,'size':len(data),'sha256':hashlib.sha256(data).hexdigest()})
(output/'manifest.json').write_text(json.dumps(manifest,indent=1),encoding='utf-8')
print('Preflight passed:',len(files),'files',sum(v['size'] for v in manifest),'bytes',flush=True)
cab=output/'Runtime.cab'
FCICreate(str(cab),[(str(payload/v['path']),v['id']) for v in manifest])
print('Embedded media prepared',cab.stat().st_size,flush=True)
