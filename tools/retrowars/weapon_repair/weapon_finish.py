"""Final local mesh checks and texture projections. No game data is embedded."""
import base64, json
from pathlib import Path
from functools import lru_cache
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

@lru_cache(maxsize=32)
def pixels(file):
    with Image.open(file) as im:return np.array(im.convert('RGB'))

def g36_stock_seams(root,out,preview):
    from assets import ARCHIVES
    from weapon_panels import components, frame

    mesh=ARCHIVES['first'].meshes['g36c']
    local=mesh.xyz[mesh.indices]@frame('g36c')
    panels=[ids for ids in components(mesh) if ids[0] in (900,1039)]
    shape=local[np.concatenate(panels),:,:2]
    low,high=shape.min((0,1)),shape.max((0,1))
    size=np.array([512,320])
    uv=(12+(local[:,:,:2]-low)/(high-low)*(size-24))/size
    uv[:,:,1]=1-uv[:,:,1]

    # Use the stock's projected outline to follow the struts, the openings
    # and the edge of the pad. Paint each piece separately at the joint.
    y,x=np.indices((size[1],size[0]))
    rng=np.random.default_rng(360)
    grain=rng.normal(0,1.3,x.shape)+np.sin(y*.78+x*.027)*.55
    output=(29.5+grain).copy()
    selected=[]
    for panel_index,ids in enumerate(panels):
        triangles=local[ids]
        normal=np.cross(triangles[:,1]-triangles[:,0],triangles[:,2]-triangles[:,0])
        ids=ids[np.abs(normal).argmax(1)==2]
        selected.extend(ids)
        mask=Image.new('L',tuple(size),0)
        draw=ImageDraw.Draw(mask)
        for polygon in uv[ids]*size:
            draw.polygon([tuple(p) for p in polygon],fill=255)
        inside=np.asarray(mask)>0
        edge1=inside & (np.asarray(mask.filter(ImageFilter.MinFilter(5)))==0)
        edge2=inside & ~edge1 & (np.asarray(mask.filter(ImageFilter.MinFilter(11)))==0)
        base=28 if panel_index==0 else 24
        output[inside]=(base+grain)[inside]
        output[edge1]-=5
        output[edge2]+=(4+2*np.sin(x*.13+y*.19))[edge2]
        # Extend the dark contour into atlas padding to prevent mip bleed.
        border=(np.asarray(mask.filter(ImageFilter.MaxFilter(5)))>0)&~inside
        output[border]=base-5
    rgb=np.rint(np.clip(output[:,:,None]+[0,1,1],0,255)).astype('u1')
    file=out/'DD_G36C'/'g36c_stock_seams.png'
    file.parent.mkdir(exist_ok=True)
    Image.fromarray(rgb).save(file)
    if preview:
        bundle=preview/'weapon-repair-g36c-stock-texture.js'
        data='data:image/png;base64,'+base64.b64encode(file.read_bytes()).decode()
        bundle.write_text('receiveAsset('+json.dumps('preview/'+bundle.name)+','+json.dumps(data)+');',
                          encoding='utf8')
    return file,np.asarray(selected),uv

def lift_famas_stock_shadows(root,out,preview):
    source=root/'Texture/1stWeapons/FAMAS_2.dds'
    rgb=pixels(source).astype(float)
    luminance=rgb.mean(axis=2)
    # Lift the low end gently and keep the original print and highlights.
    lift=20*np.maximum(0,1-luminance/43)**1.35
    result=np.rint(np.clip(rgb+lift[:,:,None],0,255)).astype('u1')
    file=out/'DC_FAMAS'/'famas_stock_shadows.png'
    file.parent.mkdir(exist_ok=True)
    Image.fromarray(result).save(file)
    if preview:
        bundle=preview/'weapon-repair-famas-stock-texture.js'
        data='data:image/png;base64,'+base64.b64encode(file.read_bytes()).decode()
        bundle.write_text('receiveAsset('+json.dumps('preview/'+bundle.name)+','+json.dumps(data)+');',
                          encoding='utf8')
    return file

def clean_aw(root,out,preview):
    original='Texture/1stWeapons/awm_3.dds'
    rgb=pixels(root/original).copy()
    r,g,b=rgb.astype(float).transpose(2,0,1)
    # Extend neighboring opaque colors into the red atlas padding. Operate
    # before mip generation so distant views cannot bleed red across UV seams.
    bad=(r>g+18)&(r>b+9)
    while bad.any():
        count=np.zeros(bad.shape,int);total=np.zeros(rgb.shape,float)
        for axis in (0,1):
            for step in (-1,1):
                ok=np.roll(~bad,step,axis)
                count+=ok;total+=np.roll(rgb,step,axis)*ok[:,:,None]
        fill=bad&(count>0)
        if not fill.any():raise ValueError('AI AW texture has no usable neighbors')
        rgb[fill]=np.rint(total[fill]/count[fill,None])
        bad[fill]=False
    file=out/'DG_AI_AW'/'awm_3_padded.png'
    file.parent.mkdir(exist_ok=True)
    Image.fromarray(rgb).save(file)
    if preview:
        bundle=preview/'weapon-repair-awm-texture.js'
        bundle.write_text('receiveAsset("preview/'+bundle.name+'","data:image/png;base64,'+base64.b64encode(file.read_bytes()).decode()+'");',encoding='utf8')
    return file

@lru_cache(maxsize=128)
def tile(path,level):
    img=pixels(path).astype(float);h,w=img.shape[:2]
    n=min(24,h//4,w//4)
    blocks=img[:h//n*n,:w//n*n].reshape(h//n,n,w//n,n,3)
    avg=blocks.mean((1,3));contrast=blocks.mean(4).std((1,3))
    spread=np.ptp(blocks,axis=(1,3,4))
    score=np.linalg.norm(avg-level,axis=2)+2*abs(contrast-4)+.35*spread+2*np.maximum(spread-36,0)
    y,x=np.unravel_index(score.argmin(),score.shape)
    return np.array([x+.5,y+.5])*n/[w,h],n*.41/np.array([w,h])

def project(tri,path,level=26):
    center,radius=tile(path,level)
    d=tri-tri.mean((0,1))
    _,_,axes=np.linalg.svd(d.reshape(-1,3),full_matrices=False)
    uv=d@(axes[:2]+np.array([[.09],[-.07]])*axes[2]).T
    return center+radius*uv/np.maximum(abs(uv).max((0,1)),1e-10)

def weld_roundoff(xyz,faces,stats):
    """Unify near-coincident corners only within a rigid, connected surface.

    The source is quantized in .0001 units. Some seams differ by one
    increment in two coordinates. UVs are stored per corner, not per vertex.
    """
    from collections import defaultdict
    neighbors=defaultdict(set)
    for a,b,c in faces:
        neighbors[a].update((b,c))
        neighbors[b].update((a,c))
        neighbors[c].update((a,b))
    mapping=np.arange(len(xyz),dtype=faces.dtype)
    # Sort along X to avoid comparing all pairs. A shared edge or two
    # common neighbors distinguish slivers/duplicates from nearby shells.
    active=[]
    eps=.00016
    for i in sorted(neighbors,key=lambda i:float(xyz[i,0])):
        active=[j for j in active if xyz[i,0]-xyz[j,0]<=eps]
        for j in active:
            if np.linalg.norm(xyz[i]-xyz[j])>eps:continue
            if j in neighbors[i] or len(neighbors[i]&neighbors[j])>=2:
                mapping[i]=j
                stats['welded_corners']+=1
                break
        else:active.append(i)
    return mapping[faces]

def finish(geometry,paths,root,group,label,seen,stats,generated):
    xyz,f,uv,mat=geometry
    if len(f)==0:return geometry
    if f.max()>=len(xyz) or not np.isfinite(xyz).all() or not np.isfinite(uv).all():
        raise ValueError('Invalid mesh '+label)
    if label in ('AW50f_body','AW50f_body (reconstructed side)',
                 'mp7_1st_body','mp7_1st_body (reconstructed side)'):
        f=weld_roundoff(xyz,f,stats)
    tri=xyz[f].astype(float)
    areas=np.linalg.norm(np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]),axis=1)
    keep=np.ones(len(f),bool)
    for i,face in enumerate(np.rint(tri*10000).astype('i8')):
        key=tuple(sorted(map(tuple,face)))
        if areas[i]<1e-8 or key in seen:
            keep[i]=False
            stats['degenerate' if areas[i]<1e-8 else 'duplicate']+=1
        else:seen.add(key)
    tri,f,uv,mat=tri[keep],f[keep],uv[keep].copy(),mat[keep]
    stats['faces']+=len(f)
    if not paths or not len(f):return xyz,f,uv,mat
    for material in np.unique(mat):
        ids=np.flatnonzero(mat==material)
        path=root/paths[int(material)%len(paths)]
        if not path.is_file():continue
        coords=uv[ids];a=coords[:,1]-coords[:,0];b=coords[:,2]-coords[:,0]
        collapsed=abs(a[:,0]*b[:,1]-a[:,1]*b[:,0])<1e-9
        bad=collapsed.copy()
        # Check the edges of UV islands too. A bright centroid can conceal
        # broad strips of atlas padding along the stock, rail and grip.
        base=label.split(' (')[0].lower()
        if base in ('famas_body','mp7_1st_body','tmp9'):
            from weapon_panels import frame
            local=tri[ids]@frame(base)
            x,y,z=local.mean(1).T
            if base=='famas_body':
                region=((x<99)&(y<-14))|((x>108)&(x<121)&(y<-17))
            elif base=='tmp9':
                region=(x>111)&(x<141)&(y>2.1)&(y<3.8)
            else:
                region=(x>119)&(x<147)&(y<-3.7)&(y>-5.4)
            im=pixels(path)
            weights=np.array([[a,b,10-a-b] for a in range(11) for b in range(11-a)])/10
            u,v=(((weights@coords)%1)*im.shape[:2][::-1]).astype(int).transpose(2,0,1)
            dark=im[v,u].mean(2)<13
            bad|=region&(dark.mean(1)>.075)
            if label.endswith('(rail right wall)'):bad[:]=True
        stats['source_flat_uv']+=0 if generated else int(collapsed.sum())
        if group in ('DC_FAMAS','DD_G36C'):
            im=pixels(path)
            samples=(coords*.65+coords.mean(1,keepdims=True)*.35)%1
            a,b=(samples*im.shape[:2][::-1]).astype(int).transpose(2,0,1)
            colors=im[b,a].astype(float)
            bad|=colors.mean((1,2))<5
            if group=='DC_FAMAS':
                bad|=np.max(abs(colors-[33,36,33]),axis=(1,2))<4
        # Map connected bad faces with a common projection per orientation.
        selected=ids[bad]
        if len(selected):
            t=tri[selected];norm=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0])
            for axis in range(3):
                group_ids=selected[np.abs(norm).argmax(1)==axis]
                if len(group_ids):uv[group_ids]=project(tri[group_ids],path)
            stats['uv_remapped']+=len(selected)
        if generated or collapsed.any():
            q=uv[ids].astype(float)
            for i in ids[abs(np.linalg.det(q[:,1:]-q[:,:1]))<1e-10]:
                uv[i]=project(tri[i:i+1],path)[0]
    return xyz,f,uv,mat

def audit(out,groups):
    report={}
    for name in groups:
        path=out/name/'mesh.json'
        if not path.exists():continue
        edges={};flat=invalid=duplicate=zero=count=0
        for part in json.loads(path.read_text(encoding='utf8'))['parts']:
            read=lambda key,dtype:np.frombuffer(base64.b64decode(part[key]),dtype)
            xyz=read('xyz','<f4').reshape(-1,3);idx=read('idx','<u2').reshape(-1,3)
            uv=read('uv','<f4').reshape(-1,3,2).astype(float)
            if len(uv)!=len(idx) or len(read('material','<u2'))!=len(idx):raise ValueError(name)
            invalid+=int((idx>=len(xyz)).sum())
            tri=xyz[idx].astype(float);count+=len(tri)
            zero+=int((np.linalg.norm(np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]),axis=1)<1e-8).sum())
            flat+=int((abs(np.linalg.det(uv[:,1:]-uv[:,:1]))<1e-10).sum())
            part_edges=edges.setdefault(part['bone'],{})
            for face in np.rint(tri*1000).astype('i8'):
                a,b,c=map(tuple,face)
                for e in ((a,b),(b,c),(c,a)):
                    k=tuple(sorted(e));part_edges[k]=part_edges.get(k,0)+1
        report[name]=dict(faces=count,invalid_indices=invalid,zero_area=zero,flat_uv=flat,
            boundary_edges=sum(n==1 for bucket in edges.values() for n in bucket.values()),
            shared_by_over_two=sum(n>2 for bucket in edges.values() for n in bucket.values()))
    (out/'face-audit.json').write_text(json.dumps(report,indent=2),encoding='utf8')
