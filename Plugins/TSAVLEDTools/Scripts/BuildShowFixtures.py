"""Compile local GDTFs for the standalone picker, preserving the previous catalog.

Run from the project root: python Plugins/TSAVLEDTools/Scripts/BuildShowFixtures.py
Only dependency beyond Python 3.10+ is NumPy. No application, driver, or vendor
library required. Source archives and author names are preserved unmodified.
Models.bin stores welded pivot-relative vertices (XYZ cm and unit normals,
little-endian floats) followed by triangle indices (little-endian uint32).
"""
import os
for env in ('OPENBLAS_NUM_THREADS','OMP_NUM_THREADS','MKL_NUM_THREADS'):
    os.environ[env]='1'
import argparse, collections, csv, hashlib, json, math, re, struct
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from zipfile import ZipFile
from xml.etree import ElementTree as ET
import numpy as np

ROOT=Path(__file__).resolve().parents[3]
I=np.eye(4)
UE=np.array([100.,-100.,100.])

def number(x,default=0.):
    try:
        n=float(x)
        return n if math.isfinite(n) else default
    except (TypeError,ValueError):
        return default

def matrix(node):
    rows=re.findall(r'\{([^{}]+)\}',node.get('Position',''))
    if len(rows)!=4:return I
    m=np.array([[number(s) for s in row.split(',')] for row in rows])
    return m if m.shape==(4,4) and np.max(np.abs(m))<=100 else I

def apply(v,m):
    return v @ m[:3,:3].T+m[:3,3]

def merge(parts):
    vs=[];ts=[];start=0
    for v,t in parts:
        if not len(v) or not len(t):continue
        vs.append(v)
        ts.append(t+start)
        start+=len(v)
    if not vs:raise ValueError('empty geometry')
    return np.concatenate(vs).astype(float),np.concatenate(ts).astype(np.int64)

def read3ds(data):
    # 3DS points are already in master coordinates. The per-object local
    # matrix is a pivot for animation, not another mesh transform.
    parts=[]
    def chunks(start,end,level=0):
        if level>15:raise ValueError('nested 3ds')
        v=t=None
        while start+6<=end:
            code,size=struct.unpack_from('<HI',data,start)
            if size<6 or start+size>end:raise ValueError('bad 3ds chunk')
            pos=start+6
            if code in (0x4d4d,0x3d3d,0x4000,0x4100):
                if code==0x4000:pos=data.index(b'\0',pos,start+size)+1
                chunks(pos,start+size,level+1)
            elif code==0x4110:
                n=struct.unpack_from('<H',data,pos)[0]
                v=np.frombuffer(data,'<f4',count=n*3,offset=pos+2).reshape(-1,3)
            elif code==0x4120:
                n=struct.unpack_from('<H',data,pos)[0]
                t=np.frombuffer(data,'<u2',count=n*4,offset=pos+2).reshape(-1,4)[:,:3].astype(np.int64)
            start+=size
        if v is not None and t is not None:parts.append((v,t))
    chunks(0,len(data))
    return merge(parts)

def readglb(data,dimensions):
    if data[:4]!=b'glTF':raise ValueError('bad glb')
    end=20+struct.unpack_from('<I',data,12)[0]
    doc=json.loads(data[20:end])
    binary=memoryview(data)[end+8:]
    def accessor(i):
        a=doc['accessors'][i]
        b=doc['bufferViews'][a['bufferView']]
        pos=b.get('byteOffset',0)+a.get('byteOffset',0)
        f={5121:'u1',5123:'<u2',5125:'<u4',5126:'<f4'}[a['componentType']]
        n={'SCALAR':1,'VEC3':3}[a['type']]
        w=np.dtype(f).itemsize
        return np.ndarray((a['count'],n),dtype=f,buffer=binary,offset=pos,strides=(b.get('byteStride',n*w),w))
    parts=[]
    def visit(i,parent,depth):
        if depth>60 or len(parts)>2500:raise ValueError('nested glb')
        node=doc['nodes'][i]
        if 'matrix' in node:
            local=np.array(node['matrix']).reshape(4,4).T
        else:
            x,y,z,w=node.get('rotation',(0,0,0,1))
            local=I.copy()
            local[:3,:3]=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
                [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
                [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])*node.get('scale',(1,1,1))
            local[:3,3]=node.get('translation',(0,0,0))
        world=parent@local
        if 'mesh' in node:
            for p in doc['meshes'][node['mesh']]['primitives']:
                if p.get('mode',4)!=4:continue
                v=apply(accessor(p['attributes']['POSITION']),world)
                t=(accessor(p['indices']).ravel().astype(np.int64) if 'indices'in p else np.arange(len(v))).reshape(-1,3)
                if np.linalg.det(world[:3,:3])<0:t=t[:,::-1]
                parts.append((v,t))
        for j in node.get('children',[]):visit(j,world,depth+1)
    for i in doc['scenes'][doc.get('scene',0)]['nodes']:visit(i,I,0)
    v,t=merge(parts)
    # GLBs normally use Y up, but a number of exports contain Z-up mesh data.
    # Check native and swapped bounds against the profile dimensions.
    def score(ext):
        a=np.log(np.maximum(ext,1e-8)/np.maximum(dimensions,1e-8))
        return np.ptp(a)
    ext=np.ptp(v,axis=0)
    if score(ext[[0,2,1]])<=score(ext)+.025:v=v[:,[0,2,1]]*[1,-1,1]
    return v,t

def primitive(kind,dims,n=20):
    if kind in ('Cylinder','Head','Conventional','Conventional1_1','Sphere'):
        a=np.arange(n)*2*np.pi/n
        v=np.column_stack([np.tile(np.cos(a),2),np.tile(np.sin(a),2),np.repeat([-1.,1.],n)])
        t=[]
        for i in range(n):
            j=(i+1)%n
            t.extend([(i,j,n+j),(i,n+j,n+i)])
            if 0<i<n-1:t.extend([(0,j,i),(n,n+i,n+j)])
        return v*dims*.5,np.array(t)
    if kind=='Yoke':
        parts=[]
        for side in (-1,1):
            v,t=primitive('Cube',dims*[.125,1,1])
            parts.append((v+dims*[.4375*side,0,0],t))
        v,t=primitive('Cube',dims*[.75,1,.2])
        return merge(parts+[(v+dims*[0,0,.4],t)])
    v=np.array([[-1,-1,-1],[1,-1,-1],[1,1,-1],[-1,1,-1],[-1,-1,1],[1,-1,1],[1,1,1],[-1,1,1]],float)
    t=np.array([(0,2,1),(0,3,2),(4,5,6),(4,6,7),(0,1,5),(0,5,4),(1,2,6),(1,6,5),(2,3,7),(2,7,6),(3,0,4),(3,4,7)])
    return v*dims*.5,t

def simplify(v,t,budget):
    # Position clustering preserves the whole outline, unlike dropping triangles.
    ext=np.maximum(np.ptp(v,axis=0),1e-9)
    size=max(ext)
    low=v.min(0)
    def group(steps):
        c=np.rint((v-low)/ext*np.maximum(steps*ext/size,4)).astype(np.int64)
        _,indices,inverse=np.unique((c[:,0]<<40)|(c[:,1]<<20)|c[:,2],return_index=True,return_inverse=True)
        return indices,inverse.ravel()
    indices,inv=group(500000 if len(v)<budget*3 else max(20,int(math.sqrt(budget))))
    if len(indices)>budget:
        steps=max(8,int(math.sqrt(budget)*.8))
        while True:
            indices,inv=group(steps)
            if len(indices)<=budget or steps<=8:break
            steps=max(8,int(steps*.75))
    v=v[indices]
    t=inv[t]
    t=t[(t[:,0]!=t[:,1])&(t[:,1]!=t[:,2])&(t[:,2]!=t[:,0])]
    if len(t)>budget*2:
        ordered=np.sort(t,axis=1)
        _,unique=np.unique((ordered[:,0]<<40)|(ordered[:,1]<<20)|ordered[:,2],return_index=True)
        t=t[unique]
    if len(t):
        used,ids=np.unique(t,return_inverse=True)
        v=v[used];t=ids.reshape(-1,3)
    return v,t

def packed(v,t):
    if not np.isfinite(v).all() or np.max(np.abs(v))>2500:raise ValueError('bad scaled bounds')
    v,t=simplify(v,t,5500)
    if not len(t):raise ValueError('collapsed triangles')
    v=v.round(5)
    a,b,c=v[t[:,0]],v[t[:,1]],v[t[:,2]]
    face=-np.cross(b-a,c-a)
    length=np.linalg.norm(face,axis=1)
    ok=length>1e-8
    t=t[ok];face=face[ok]/length[ok,None]
    if not len(t):raise ValueError('no triangles')
    # GDTF right handed -> UE left handed. Cross points into the surface.
    # Reverse components that arrive inside out as a single mesh.
    if np.sum(np.sum(face*(v[t[:,0]]-v.mean(0)),axis=1)*length[ok])<0:
        t=t[:,::-1];face=-face
    used,ids=np.unique(t,return_inverse=True)
    v=v[used]; t=ids.reshape(-1,3)
    normals=np.zeros_like(v)
    for i in range(3):
        normals+=np.column_stack([np.bincount(t[:,i],weights=face[:,j],minlength=len(v)) for j in range(3)])
    length=np.linalg.norm(normals,axis=1)
    normals[length<1e-6]=[0,0,1]
    normals[length>=1e-6]/=length[length>=1e-6,None]
    raw=np.column_stack([v,normals]).astype('<f4').tobytes()+t.astype('<u4').tobytes()
    return raw,len(v),t.size


def walk(roots,root):
    # A reference places the named root at the reference position and may
    # substitute a model. Each Break relocates channels relative to its parent.
    stack=[(root,I,0,1,None,(),None)]
    result=[]
    while stack and len(result)<8192:
        n,parent,offset,dmxbreak,model,ancestors,replacement=stack.pop()
        if n is None or n in ancestors or len(ancestors)>35:continue
        m=parent@(matrix(n) if replacement is None else replacement)
        if n.tag=='GeometryReference':
            b=n.find('Break')
            if b is not None:
                offset+=max(0,int(number(b.get('DMXOffset'),1))-1)
                dmxbreak=int(number(b.get('DMXBreak'),1))
            stack.append((roots.get(n.get('Geometry')),parent,offset,dmxbreak,n.get('Model'),ancestors+(n,),matrix(n)))
        else:
            result.append((n,m,offset,dmxbreak,model or n.get('Model'),ancestors))
            for child in reversed(list(n)):
                stack.append((child,m,offset,dmxbreak,None,ancestors+(n,),None))
    return result

def channels(mode,instances):
    bindings=collections.defaultdict(list)
    for n,m,offset,dmxbreak,model,ancestors in instances:
        bindings[n.get('Name')].append((offset,dmxbreak))
    entries=[]
    axes={}
    ranges=collections.defaultdict(list)
    for d in mode.findall('DMXChannels/DMXChannel'):
        logical=d.find('LogicalChannel')
        attr=logical.get('Attribute','') if logical is not None else ''
        if attr in ('Pan','Tilt','Zoom'):
            axes[attr]=d.get('Geometry')
            for f in logical.findall('ChannelFunction'):
                if f.get('Attribute',attr)==attr:
                    ranges[attr].extend([number(f.get('PhysicalFrom')),number(f.get('PhysicalTo'))])
        offsets=[int(s) for s in re.findall(r'\d+',d.get('Offset',''))][:4]
        if not offsets or offsets[0]<1:continue
        for offset,dmxbreak in bindings.get(d.get('Geometry'),[(0,1)]):
            indices=tuple(x+offset for x in offsets)
            group=dmxbreak if d.get('DMXBreak') in ('Overwrite',None,'1') else int(number(d.get('DMXBreak'),1))
            entries.append((indices,group,attr))
    span=max((max(x[0]) for x in entries),default=0)
    breaks=max((x[1] for x in entries),default=1)
    funcs=[]
    used=set()
    for indices,group,attr in sorted(entries):
        if not attr or len(indices)>4 or max(indices)>512:continue
        if tuple(range(indices[0],indices[0]+len(indices)))!=indices:
            # Preserve split fine channels without swallowing intervening attributes.
            for i,channel in enumerate(indices):
                if channel in used:continue
                used.add(channel)
                funcs.append(dict(name=attr if i==0 else attr+'_Fine'+str(i),channel=channel,size=1))
            continue
        if any(i in used for i in indices):continue
        used.update(indices)
        funcs.append(dict(name=attr,channel=indices[0],size=len(indices)))
    return dict(name=mode.get('Name') or 'Default',span=span,breaks=breaks),funcs,axes,ranges

def selected(ft):
    roots={n.get('Name'):n for n in ft.find('Geometries')}
    first=next(iter(roots.values()),None)
    cache={}
    modes=[]
    best=None
    for mode in ft.findall('DMXModes/DMXMode'):
        root=roots.get(mode.get('Geometry'),first)
        if root not in cache:cache[root]=walk(roots,root)
        ins=cache[root]
        desc,funcs,axes,ranges=channels(mode,ins)
        modes.append(desc)
        if not (0<desc['span']<=512 and desc['breaks']==1 and funcs):continue
        score=(bool(ins),len(axes),any(x['name']=='Dimmer' for x in funcs),any(x['name'].startswith('Color') for x in funcs),any(n.tag=='Beam' for n,*_ in ins))
        if best is None or best[0]<score:
            best=(score,desc,funcs,axes,ranges,ins)
    unsafe=best is None
    if unsafe:
        ins=max(cache.values(),key=len,default=walk(roots,first))
        mode=ft.find('DMXModes/DMXMode')
        _,_,axes,ranges=channels(mode,ins) if mode is not None else ({},{},{},{})
        desc=dict(name='TSAV Preview 9 Ch',span=9)
        funcs=[]
    else:_,desc,funcs,axes,ranges,ins=best
    return ins,axes,ranges,dict(mode=desc['name'],span=desc['span'],functions=funcs,modes=modes,unsafe=unsafe)

def dimensions(m):
    dims=np.array([number(m.get(k)) for k in ('Length','Width','Height')])
    if dims.max()>25:dims/=1000.
    return np.clip(dims,0,8)

def load_model(z,items,m):
    dims=dimensions(m)
    key=Path(m.get('File','')).name.lower()
    if key.endswith(('.glb','.3ds')):key=key[:-4]
    if key:
        for ext in ['glb','3ds']:
            file=items.get(key+'.'+ext)
            if not file:continue
            try:
                if z.getinfo(file).file_size>100_000_000:continue
                data=z.read(file)
                v,t=read3ds(data) if ext=='3ds' else readglb(data,dims)
                if not len(t) or np.max(t)>=len(v) or not np.isfinite(v).all():continue
                extents=np.ptp(v,axis=0)
                valid=(dims>1e-5)&(extents>1e-8)
                if valid.any():
                    scale=np.full(3,np.median(dims[valid]/extents[valid]))
                    scale[valid]=dims[valid]/extents[valid]
                    v*=scale
                elif max(extents)>6:v*=.3/max(extents)
                if max(np.abs(v.mean(0)))>max(1,3*np.ptp(v,axis=0).max()):v-=(v.min(0)+v.max(0))/2
                if np.ptp(v,axis=0).max()>.0001:
                    v,t=simplify(v,t,5100)
                    if len(t):return v,t,ext
            except (ValueError,IndexError,KeyError,TypeError,OverflowError,struct.error,ZeroDivisionError,UnicodeError):
                continue
    if max(dims)<.00005:dims=np.array([.1,.1,.03])
    return (*primitive(m.get('PrimitiveType'),np.maximum(dims,.0005)),'proxy' if key and m.get('PrimitiveType') in ('Undefined',None) else 'primitive')

def joint(axes,ins):
    candidates=[n for n,m,o,b,model,anc in ins if n.tag=='Axis']
    pan=next((n for n in candidates if n.get('Name')==axes.get('Pan')),None)
    tilt=next((n for n in candidates if n.get('Name')==axes.get('Tilt')),None)
    if 'Pan' in axes and candidates and (pan is None or pan is tilt):pan=candidates[0]
    if 'Tilt' in axes and candidates and (tilt is None or pan is tilt):tilt=candidates[1 if pan is not None and len(candidates)>1 else 0]
    # GDTF files from early exporters can bind moving controls to ordinary
    # Geometry nodes. The transform of the complete subtree must move with
    # the beam, including when the axis is a virtual, manually set tilt.
    def assigned(control):
        name=axes.get(control,'').strip().lower()
        return next((n for n,*_ in ins if name and n.tag=='Geometry' and n.get('Name','').strip().lower()==name),None)
    if pan is None:pan=assigned('Pan')
    if tilt is None:tilt=assigned('Tilt')
    if pan is tilt:pan=None
    return pan,tilt

def vec(v):
    return v.round(5).tolist()

def assembly(z,ft,ins,axes):
    nodes=ft.findall('Models/Model')
    models={}
    items={}
    for entry in sorted(z.namelist(),key=lambda s:('_low' in s or '_high' in s,len(s))):
        if not entry.lower().startswith('models/'):continue
        items.setdefault(Path(entry).name.lower(),entry)
        try:
            alias=entry.encode('cp437').decode('utf8')
            items.setdefault(Path(alias).name.lower(),entry)
        except UnicodeError:pass
    for model in nodes:
        # Some profiles declare the same ID twice, first the authored mesh,
        # then a template primitive with an empty or absent file.
        file=model.get('File','').lower()
        if model.get('Name') not in models or any(file+'.'+e in items for e in ('glb','3ds')):
            models[model.get('Name')]=model
    pan,tilt=joint(axes,ins)
    def origin(j,fallback):
        return next((m[:3,3]*UE for n,m,*_ in ins if n is j),fallback)
    pp=origin(pan,np.zeros(3))
    tp=origin(tilt,pp)
    # Each rendered housing has a single tilt axis. Parallel-head battens
    # need all heads on the same transverse line, not only the last named
    # channel. A repeated pan channel similarly centres on the assembly.
    grouped=ft.get('Name','').strip() in ('COLORado PXL Curve 5','Volero Wave')
    siblings=set()
    if grouped and tilt is not None:
        siblings={n for n,m,o,b,k,a in ins if n.tag=='Axis' and k==tilt.get('Model')}
        tp=np.mean([m[:3,3]*UE for n,m,o,b,k,a in ins if n in siblings],axis=0)
        if pan is not None:pp=tp.copy()
    out=collections.defaultdict(list)
    beams=[];cache={};sources=set();repairs=[]
    pixels_only=any(n.tag=='Beam' for n,*_ in ins) and all(n.get('BeamType')=='None' for n,*_ in ins if n.tag=='Beam')
    for n,m,offset,dmxbreak,key,ancestors in ins:
        if ft.get('Name')=='Smart Hybrid 280 Pro' and not key:
            key=n.get('Name')
            if 'Matched missing model links' not in repairs:repairs.append('Matched missing model links')
        if ft.get('Name') in ('Aquaray 500 SBW','Sparkly 300B'):
            # These two source files bind the model list in reverse order.
            key={'Beam':'Base','Base':'Beam','Yoke':'Head','Head':'Yoke'}.get(key,key)
            if 'Restored model order' not in repairs:repairs.append('Restored model order')
        model=models.get(key)
        if n.tag in ('WiringObject','Inventory','PinPatch','MediaServerCamera'):continue
        if model is not None and model.get('PrimitiveType')=='Pigtail':continue
        role='head' if tilt is not None and (tilt is n or tilt in ancestors) else 'yoke' if pan is not None and (pan is n or pan in ancestors) else 'base'
        if grouped and (n in siblings or not siblings.isdisjoint(ancestors)):
            role='head'
        if n.tag=='Beam':
            if n.get('BeamType')=='None' and not pixels_only:continue
            radius=np.clip(number(n.get('BeamRadius'),.015),.001,.6)
            if radius<.002 and model is not None:radius=max(radius,min(dimensions(model)[:2])*.5)
            beams.append((n,m,radius))
            role='lens'
        if model is None:
            if role!='lens':continue
            v,t=primitive('Cylinder',np.array([2*radius,2*radius,.002]),10)
            sources.add('primitive')
        else:
            if key not in cache:cache[key]=load_model(z,items,model)
            v,t,source=cache[key]
            sources.add(source)
        if len(out[role])>=2048:continue
        if len(v)>128 and len(ins)>140 and role=='lens':
            v,t=simplify(v,t,90)
        v=apply(v,m)*UE
        if np.linalg.det(m[:3,:3])<0:t=t[:,::-1]
        out[role].append((v,t))
    if grouped:repairs.append('Linked parallel head axes')
    if ft.get('Name')=='CPX-412OB II' and len(beams)==12:
        # Its only supplied housing is a millimetre-wide placeholder. Use
        # the given radius, laying the twelve overlapping cells out as a bar.
        pitch=beams[0][2]*213
        v,t=primitive('Cube',np.array([12*pitch,pitch*1.1,pitch*.72]))
        out['base']=[(v+[0,0,-pitch*.36],t)]
        out['lens']=[]
        for i in range(12):
            v,t=primitive('Cylinder',np.array([pitch*.88,pitch*.88,.16]))
            out['lens'].append((v+[(i-5.5)*pitch,0,-pitch*.72],t))
        sources.add('proxy');repairs.append('Twelve-cell preview body')
    if ft.get('Name')=='Sparkly Wash 7'  and out.get('lens') and not out.get('head'):
        # Source contains a valid pan/tilt chain and a single abstract emitter.
        # Supply a proxy around those actual pivots instead of a floating pixel.
        for role,size,pos,primitive_type in [('base',[23,17,8],[0,0,-4],'Cube'),
            ('yoke',[23,6,14],pp,'Yoke'),('head',[16,16,11],tp,'Head')]:
            v,t=primitive(primitive_type,np.array(size))
            out[role].append((v+pos,t))
        out['lens']=[]
        for i in range(7):
            v,t=primitive('Cylinder',np.array([4.4,4.4,.4]))
            phase=i*np.pi/3
            offset=np.array([5*math.cos(phase),5*math.sin(phase),0]) if i else np.zeros(3)
            out['lens'].append((v+tp+offset+[0,0,-5.5],t))
        repairs.append('Seven-pixel proxy on source pivots');sources.add('proxy')
    if out.get('yoke') and out.get('base'):
        base=np.concatenate([v for v,t in out['base']])
        yoke=np.concatenate([v for v,t in out['yoke']])
        gap=base[:,2].min()-yoke[:,2].max()
        if .08<gap<15:
            # Primitive bases can be referenced to their top mounting surface
            # instead of their centre. Complete the visible shaft to the yoke.
            diameter=min(7,max(2,min(np.ptp(yoke,axis=0)[:2])*.7))
            v,t=primitive('Cylinder',np.array([diameter,diameter,gap+.1]))
            out['base'].append((v+[pp[0],pp[1],base[:,2].min()-gap/2],t))
            repairs.append('Bridged pan shaft');sources.add('primitive')
    if not any(out.get(k) for k in ('base','yoke','head')) and not out.get('lens'):
        # Unmodelled control-only profiles still have a selectable body.
        v,t=primitive('Cube',np.array([24,16,8]))
        out['base'].append((v-[0,0,4],t))
        sources.add('proxy')
    if not beams and 'head' in out and 'Beam' in models and 'Tilt' in axes:
        # If a moving head has a separate but unreferenced emitter definition,
        # attach the orphaned aperture to its head at the housing's front face.
        node=ft.find('.//Beam')
        if node is None:node=ET.Element('Beam',attrib={'BeamAngle':'24'})
        v,t,source=load_model(z,items,models['Beam'])
        verts=np.concatenate([q for q,r in out['head']])
        point=(verts.min(0)+verts.max(0))*.5
        point[2]=verts[:,2].min()
        v=v*UE
        v+=point-(v.min(0)+v.max(0))*.5
        out['lens'].append((v,t));sources.add(source)
        m=I.copy();m[:3,3]=point/UE
        beams.append((node,m,.04));repairs.append('Attached orphan aperture')
    if not beams and ft.get('Name')=='Romeo 700 FS6 HD Theater':
        verts=np.concatenate([q for q,r in out['base']])
        point=(verts.min(0)+verts.max(0))*.5;point[2]=verts[:,2].min()
        v,t=primitive('Cylinder',np.array([20.,20.,.3]))
        out['lens'].append((v+point,t));sources.add('primitive')
        m=I.copy();m[:3,3]=point/UE
        beams.append((ET.Element('Beam',attrib={'BeamAngle':'24'}),m,.1))
        repairs.append('Synthesized aperture')
    if beams:
        beam=max(beams,key=lambda b:b[2])
        axis=beam[1][:3,2]*[-1.,1.,-1.]
        if np.linalg.norm(axis)<.01:axis=np.array([0.,0.,-1.])
        axis/=np.linalg.norm(axis)
        lens=np.mean([m[:3,3]*UE for n,m,r in beams],axis=0)
        angle=number(beam[0].get('BeamAngle'),24)
        watts=number(beam[0].get('PowerConsumption'))
        # Some exports orient a beam matrix backwards, or define the origin
        # inside a solid primitive. Prefer the authored aperture side when
        # its offset from centre clearly identifies the front.
        housing=out.get('head') or out.get('base') or out.get('yoke')
        if housing:
            verts=np.concatenate([v for v,t in housing])
            if ft.get('Name')=='COLORado PXL Curve 5':
                # This source offsets the central disk three times and
                # places the small white apertures on the opposite side.
                # Preserve each head's actual XY offsets, separating the
                # emissive faces by their model-defined thickness.
                plane=verts[:,2].min()-.04
                aligned=[]
                for v,t in out['lens']:
                    shift=plane-v[:,2].min()
                    aligned.append((v+[0,0,shift],t))
                out['lens']=aligned
                repairs.append('Aligned five central disks and white apertures')
            if ft.get('Name')=='Vintage Bar':
                # The thin RGB border strips in this file lie in the XZ
                # plane instead of the face of the amber reflector bank.
                aligned=[]
                for (v,t),(n,m,r) in zip(out['lens'],beams):
                    if n.get('Name')=='RGBL Main':
                        center=m[:3,3]*UE
                        v=(v-center)[:,[0,2,1]]*[1,-1,1]+center
                        v[:,2]+=verts[:,2].min()-.05-v[:,2].min()
                    aligned.append((v,t))
                out['lens']=aligned
                repairs.append('Aligned border emitters')
            if ft.get('Name') in ('Pixel Bar 120IP','Pixel Bar 30IP'):
                positions=np.concatenate([v for v,t in out['lens']])
                dx=(verts[:,0].min()+verts[:,0].max()-positions[:,0].min()-positions[:,0].max())*.5
                out['lens']=[(v+[dx,0,0],t) for v,t in out['lens']]
                repairs.append('Aligned pixel bar centres')
            real=np.concatenate([v for v,t in out['lens']])
            center=(verts.max(0)+verts.min(0))*.5
            face=(real.max(0)+real.min(0))*.5
            if ft.get('Name','').startswith(('ZENIT W600','ZENIT W300','ZENIT B200')):
                if abs(axis[0])>.98 and np.ptp(real[:,0])<1.5:
                    temp=(real-face)[:,[2,0,1]]+face
                    out['lens']=[((v-face)[:,[2,0,1]]+face,t) for v,t in out['lens']]
                    real=temp;axis=np.array([0.,1.,0.]);repairs.append('Panel orientation')
            depth=np.ptp(real@axis)
            if depth>8 and depth>max(np.percentile(np.ptp(real,axis=0),50)*2.,10):
                size=np.ptp(real,axis=0)
                least=np.argmin(size)
                if abs(axis[least])<.01:
                    axis=np.eye(3)[least]*(1 if face[least]>center[least] else -1)
                    repairs.append('Tube orientation')
            offset=np.dot(axis,face-center)
            solo=ft.get('Name','').lower().startswith('colorado solo bar ')
            if not solo and offset<-.25 and abs(offset)>.12*np.ptp(verts@axis) and not (tp[2]<pp[2] and axis[2]<-.99):
                axis=-axis;repairs.append('Aperture direction')
            if solo:
                # Use the front of the body, not the rear hanger.
                axis=np.array([0.,0.,-1.])
                repairs.append('Panel face toward stage')
            if not pixels_only:
                if ft.get('Name','').startswith('Robin T32 CYC'):
                    # These are angled LED banks. Keep their authored
                    # shoulder positions instead of shifting to an AABB edge.
                    shift=np.array([0.,0.,verts[:,2].min()-real[:,2].min()-.4])
                    out['lens']=[(v+shift,t) for v,t in out['lens']]
                    real+=shift
                    face+=shift
                    behind=-1.
                    repairs.append('Seated angled bank')
                else:behind=np.max(verts@axis)-np.max(real@axis)
                air_gap=np.min(real@axis)-np.max(verts@axis)
                if air_gap>.12 and abs(axis[2])>.98:
                    shift=(.02-air_gap)*axis
                    # Keep the luminous face supported by the housing.
                    if ft.get('Name')=='SB 250 FC RGBAL IP65':
                        shift[:2]=center[:2]-face[:2]
                        face=face+shift
                    out['lens']=[(v+shift,t) for v,t in out['lens']]
                    real+=shift
                    repairs.append('Seated detached lens')
                elif behind>-.035:
                    shift=(behind+.04)*axis
                    # Move single-axis emitters to the outside of the body.
                    if all(abs(np.dot(axis,m[:3,2]*[-1,1,-1]))>.97 for _,m,r in beams) or 'Panel orientation' in repairs:
                        out['lens']=[(v+shift,t) for v,t in out['lens']]
                        real+=shift
                        if behind>.5:repairs.append('Aperture on housing face')
                lens=face+axis*(np.max(real@axis)-np.dot(face,axis)+.06)
            else:lens=face
    else:
        axis=np.array([0.,0.,-1.])
        verts=np.concatenate([v for p in out.values() for v,t in p])
        lens=(verts.min(0)+verts.max(0))*.5
        lens[2]=verts[:,2].min()-.05
        angle=24;watts=0
    payload={}
    anchors={'base':0,'yoke':pp,'head':tp,'lens':tp}
    for role,parts in out.items():
        v,t=merge(parts)
        try:payload[role]=packed(v-anchors[role],t)
        except ValueError:sources.add('proxy')
    if not payload:raise ValueError('no usable geometry')
    if abs(axis[2])>.9999:axis=np.array([0.,0.,np.sign(axis[2])])
    pitch=math.degrees(math.asin(float(np.clip(axis[2],-1,1))))
    yaw=math.degrees(math.atan2(axis[1],axis[0]))
    return payload,dict(pan=vec(pp),tilt=vec(tp-pp),lens=vec(lens-tp),beam=[round(pitch,5),round(yaw,5),0],
        kind='Other' if not beams else 'Pixels' if pixels_only else 'Moving' if ('Pan' in axes or 'Tilt' in axes) else 'Array' if len(beams)>1 else 'Static',
        repairs=repairs,emitters=len(beams),sourceTypes=sorted(sources),watts=watts,embedded=bool(sources&{'glb','3ds'}),
        fallback=bool(sources&{'primitive','proxy'})),angle


def process(path):
    with ZipFile(path) as z:
        ft=ET.fromstring(z.read('description.xml')).find('FixtureType')
        token=path.stem.split('@')
        make=(ft.get('Manufacturer') or token[0]).strip()
        name=(ft.get('Name') or ft.get('LongName') or token[1]).strip()
        ident='SX_'+re.sub(r'[^a-zA-Z0-9]+','_',make+'_'+name).strip('_')[:64]+'_'+hashlib.sha256(path.name.encode()).hexdigest()[:12]
        ins,axes,ranges,mode=selected(ft)
        payload,shape,angle=assembly(z,ft,ins,axes)
        match=re.search(r'(\d+)\s*(?:ch|channels|DMX)(?:\b|_)',mode['mode'],re.I)
        if match and 1<=int(match[1])<=512 and int(match[1])!=mode['span']:
            shape['repairs'].append('Mode name and offsets disagree')
            mode['span']=max(mode['span'],int(match[1]))
        if any(func['name']=='Gobo2_Fine1' for func in mode['functions']):shape['repairs'].append('Separate DMX fine offset')
        data=dict(id=ident,source=path.name,make=make,name=name,revision=token[-1],invalid=False,**mode,**shape)
        for ax,default in [('Pan',540),('Tilt',270)]:
            values=ranges.get(ax) or [0]
            extent=max(values)-min(values)
            # Some files express angles in normalized units or 0..travel.
            # UI maps its zero to the physical rest pose, centred on travel.
            if ax not in axes:lo=hi=0
            elif extent<2 or extent>1440:lo,hi=-default/2,default/2
            elif min(values)<0<max(values):lo,hi=min(values),max(values)
            else:lo,hi=-extent/2,extent/2
            data[ax.lower()+'Min']=lo
            data[ax.lower()+'Max']=hi
        zoom=ranges.get('Zoom') or [angle]
        if max(zoom)<=1 or min(zoom)<0 or max(zoom)>180:zoom=[angle]
        data['beamMin']=float(np.clip(min(zoom),1,160))
        data['beamMax']=float(np.clip(max(zoom),1,160))
        return data,payload

def safe_process(path):
    try:return process(path)
    except Exception as exc:
        raise RuntimeError(f'{path.name} {exc}') from exc

def validate(pack,fixtures):
    seen=set()
    ids=set()
    for f in fixtures:
        key=f['id'].lower()
        assert key not in ids and f['parts'] and 1<=f['span']<=512 and f['make'] and f['name'],f
        ids.add(key)
        used=set()
        for func in f['functions']:
            a=func['channel'];b=a+func['size']-1
            assert 1<=a<=b<=f['span'] and not used.intersection(range(a,b+1))
            used.update(range(a,b+1))
        for p in f['parts']:
            if p['offset'] in seen:continue
            seen.add(p['offset'])
            pack.seek(p['offset'])
            nv=p['vertices'];ni=p['indices']
            assert nv>=3 and ni%3==0 and ni>0
            v=np.frombuffer(pack.read(24*nv),'<f4').reshape(nv,6)
            ids2=np.frombuffer(pack.read(4*ni),'<u4').reshape(-1,3)
            assert len(ids2)==ni//3 and np.max(ids2)<nv
            assert np.isfinite(v).all() and np.allclose(np.linalg.norm(v[:,3:],axis=1),1,atol=.001)
    print('PASS',len(fixtures),'profiles',len(seen),'unique parts')

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--source',type=Path,default=ROOT/'Light Fixtures')
    p.add_argument('--out',type=Path,default=ROOT/'Build'/'ShowFixtures')
    p.add_argument('--jobs',type=int,default=min(os.cpu_count() or 4,8))
    p.add_argument('--limit',type=int)
    args=p.parse_args()
    files=sorted(args.source.rglob('*.gdtf'))[:args.limit]
    if not files:raise ValueError('no profiles')
    d=args.out;d.mkdir(parents=True,exist_ok=True)
    fixtures=[];offsets={}
    with ProcessPoolExecutor(args.jobs) as pool, (d/'Models.bin.part').open('w+b') as out:
        for index,(data,payload) in enumerate(pool.map(safe_process,files,chunksize=2)):
            parts=[]
            for role,(raw,nv,ni) in payload.items():
                key=hashlib.sha256(raw).digest()
                if key not in offsets:
                    offsets[key]=out.tell()
                    out.write(raw)
                parts.append(dict(role=role,offset=offsets[key],vertices=nv,indices=ni))
            data['parts']=parts
            fixtures.append(data)
            if not (index+1)%100:print(index+1,'of',len(files),out.tell()//1048576,'MiB',flush=True)
        validate(out,fixtures)
    (d/'Fixtures.json.part').write_text(json.dumps(dict(version=1,fixtures=fixtures),separators=(',',':'),ensure_ascii=False,allow_nan=False),encoding='utf-8')
    with (d/'Fixtures.csv.part').open('w',newline='',encoding='utf-8-sig') as f:
        w=csv.writer(f)
        w.writerow(['ID','Manufacturer','Fixture','Revision','Kind','Selected mode','Footprint','Source modes','Geometry','Vertices','Triangles','Emitters','Review','Source'])
        for x in fixtures:
            notes=x['repairs'].copy()
            if x['unsafe']:notes.append('Preview patch')
            if 'proxy' in x['sourceTypes']:notes.append('Missing geometry substituted')
            if not x['emitters']:notes.append('No source beam')
            w.writerow([x['id'],x['make'],x['name'],x['revision'],x['kind'],x['mode'],x['span'],len(x['modes']),'+'.join(x['sourceTypes']),
                sum(s['vertices'] for s in x['parts']),sum(s['indices']//3 for s in x['parts']),x['emitters'],' | '.join(notes),x['source']])
    for name in ['Models.bin','Fixtures.csv','Fixtures.json']:(d/(name+'.part')).replace(d/name)
    print('Summary',dict(total=len(fixtures),embedded=sum(x['embedded'] for x in fixtures),fallback=sum(x['fallback'] for x in fixtures),unsafe=sum(x['unsafe'] for x in fixtures),modes=sum(len(x['modes']) for x in fixtures)))
    print(collections.Counter(x['kind'] for x in fixtures))
if __name__=='__main__':main()

