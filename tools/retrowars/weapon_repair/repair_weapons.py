from pathlib import Path
import argparse,base64,hashlib,itertools,json,os,re,sys
import numpy as np
from weapon_panels import sides,xm8_sides, panels, components, frame, paired_shell
from weapon_finish import clean_aw,finish,audit,project,lift_famas_stock_shadows,g36_stock_seams,weld_roundoff
from extract_filtered import WEAPONS, ORIGINAL_ONLY
from collections import Counter, defaultdict
from PIL import Image



def encode(a,dtype):
    return base64.b64encode(np.ascontiguousarray(a,dtype=dtype)).decode('ascii')

def plane_for(mesh):
    vertices=mesh.xyz.astype(np.float64)
    eig,basis=np.linalg.eigh(np.cov(vertices.T))
    candidates=[basis[:,0],*np.eye(3)]
    sampled=vertices[np.linspace(0,len(vertices)-1,min(len(vertices),300),dtype=int)]
    extent=max(np.linalg.norm(np.ptp(vertices,axis=0)),1e-6)
    best=None
    for axis in candidates:
        h=vertices@axis
        width=np.percentile(h,99)-np.percentile(h,1)
        if width>extent*.6:continue
        middle=(np.percentile(h,1)+np.percentile(h,99))/2
        for center in np.linspace(middle-width*.18,middle+width*.18,9):
            mirror=sampled-2*((sampled@axis-center)[:,None])*axis
            distance=[]
            for block in np.array_split(mirror, max(1,len(mirror)//60)):
                distance.extend(np.sqrt(((block[:,None,:]-vertices[None,:,:])**2).sum(axis=2).min(axis=1)))
            d=np.asarray(distance)
            score=np.mean(np.minimum(d/(extent*.025),1))
            if best is None or score<best[0]:best=(score,axis.copy(),float(center),float(width))
    if best is None:raise ValueError('Could not determine a symmetry plane for '+mesh.name)
    return best[1:]

def brightness(mesh):
    result=np.zeros(len(mesh.indices))
    for material in np.unique(mesh.material):
        if not mesh.textures:continue
        path=Path(os.environ['RETROWAR_ASSET_ROOT'])/mesh.textures[int(material)%len(mesh.textures)]
        if not path.is_file():continue
        with Image.open(path) as image: pixels=np.asarray(image.convert('RGB'),dtype=float)
        ids=np.flatnonzero(mesh.material==material);uv=mesh.uv[ids]
        samples=np.stack([uv.mean(axis=1),uv[:,0]*.6+uv[:,1]*.2+uv[:,2]*.2,uv[:,0]*.2+uv[:,1]*.6+uv[:,2]*.2,uv[:,0]*.2+uv[:,1]*.2+uv[:,2]*.6],axis=1)%1
        x=np.minimum((samples[:,:,0]*pixels.shape[1]).astype(int),pixels.shape[1]-1)
        y=np.minimum((samples[:,:,1]*pixels.shape[0]).astype(int),pixels.shape[0]-1)
        result[ids]=pixels[y,x].mean(axis=(1,2))
    return result

def mirror_full_side(mesh,axis,center,width):
    # Replace the incomplete side as a unit so differently triangulated patches
    # cannot overlap with a second layer of guessed faces.
    xyz=mesh.xyz.astype(np.float64);tri=xyz[mesh.indices];normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
    signed=tri.mean(axis=1)@axis-center;projected=np.abs(normal@axis)
    side=1 if projected[signed>width*.06].sum()>=projected[signed<-width*.06].sum() else -1
    source=np.flatnonzero(signed*side>width*.025)
    removed=np.flatnonzero(signed*side<-width*.025).tolist()
    if mesh.name.lower()=='g36c':
        # The barrel and forearm already span both sides in the archive.
        intact=set(int(i) for ids in components(mesh) if ids[0] in (0,370,386,456,668) for i in ids)
        source=np.array([i for i in source if i not in intact])
        removed=[i for i in removed if i not in intact]
    mirrored=xyz-2*((xyz@axis-center)[:,None])*axis
    return (mirrored.astype('f'),mesh.indices[source][:,[0,2,1]],mesh.uv[source][:,[0,2,1],:],mesh.material[source]),removed

def mirror_lower_side(mesh,axis,center,width,max_y):
    xyz=mesh.xyz.astype(float);tri=xyz[mesh.indices];normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
    signed=tri.mean(axis=1)@axis-center;projected=np.abs(normal@axis)
    side=1 if projected[signed>width*.06].sum()>=projected[signed<-width*.06].sum() else -1
    mirrored=xyz-2*((xyz@axis-center)[:,None])*axis
    safe=(tri[:,:,1].max(axis=1)<max_y)&(mirrored[mesh.indices][:,:,1].max(axis=1)<max_y)
    source=np.flatnonzero(safe&(signed*side>width*.025))
    removed=np.flatnonzero(safe&(signed*side<-width*.025)).tolist()
    return (mirrored.astype('f'),mesh.indices[source][:,[0,2,1]],mesh.uv[source][:,[0,2,1],:],mesh.material[source]),removed

def repair_collapsed_uv(mesh,axis,center,exclude,max_y):
    # Keep the original triangles, and project UVs from a nearby mirrored
    # textured triangle onto faces whose source UVs collapse to a line.
    xyz=mesh.xyz.astype(float);tri=xyz[mesh.indices];cent=tri.mean(axis=1)
    normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]);normal/=np.maximum(np.linalg.norm(normal,axis=1)[:,None],1e-10)
    uv=mesh.uv;area=np.abs((uv[:,1,0]-uv[:,0,0])*(uv[:,2,1]-uv[:,0,1])-(uv[:,1,1]-uv[:,0,1])*(uv[:,2,0]-uv[:,0,0]))
    fixed=[];coords=[];materials=[]
    for i in np.flatnonzero((area<1e-8)&(tri[:,:,1].max(axis=1)<max_y)):
        if i in exclude:continue
        points=tri[i]-2*((tri[i]@axis-center)[:,None])*axis
        reflected_normal=normal[i]-2*(normal[i]@axis)*axis
        distance=np.linalg.norm(cent-points.mean(axis=0),axis=1)
        distance[(np.abs(normal@reflected_normal)<.7)|(area<1e-6)]=1e9
        j=int(distance.argmin())
        if distance[j]>2:continue
        origin=tri[j,0];basis=np.stack((tri[j,1]-origin,tri[j,2]-origin),axis=1)
        coeff=np.linalg.lstsq(basis,(points-origin).T,rcond=None)[0].T
        weights=np.column_stack((1-coeff.sum(axis=1),coeff));weights=np.maximum(weights,0);weights/=np.maximum(weights.sum(axis=1)[:,None],1e-10)
        mapped=weights@uv[j]
        mapped_area=abs(np.linalg.det(np.stack((mapped[1]-mapped[0],mapped[2]-mapped[0]))))
        if mapped_area<1e-8:continue
        fixed.append(int(i));coords.append(mapped);materials.append(mesh.material[j])
    if not fixed:return None,[]
    return (mesh.xyz,mesh.indices[fixed],np.asarray(coords,dtype='f'),np.asarray(materials,dtype=mesh.material.dtype)),fixed

def map_added_uv(geometry):
    xyz,faces,uv,materials=geometry;uv=uv.copy();tri=xyz[faces];cent=tri.mean(axis=1)
    area=np.abs((uv[:,1,0]-uv[:,0,0])*(uv[:,2,1]-uv[:,0,1])-(uv[:,1,1]-uv[:,0,1])*(uv[:,2,0]-uv[:,0,0]))
    for i in np.flatnonzero(area<1e-8):
        distance=np.linalg.norm(cent-cent[i],axis=1);distance[(materials!=materials[i])|(area<1e-6)]=1e9
        j=int(distance.argmin())
        if distance[j]>3:continue
        origin=tri[j,0];basis=np.stack((tri[j,1]-origin,tri[j,2]-origin),axis=1)
        coeff=np.linalg.lstsq(basis,(tri[i]-origin).T,rcond=None)[0].T
        weights=np.column_stack((1-coeff.sum(axis=1),coeff));weights=np.maximum(weights,0);weights/=np.maximum(weights.sum(axis=1)[:,None],1e-10)
        mapped=weights@uv[j]
        if abs(np.linalg.det(np.stack((mapped[1]-mapped[0],mapped[2]-mapped[0]))))<1e-8:mapped=uv[j]
        uv[i]=mapped
    return xyz,faces,uv,materials

def fit_complete_mesh(target,complete):
    # The third-person medic box has closed geometry. Fit its original geometry
    # to the first-person box, retaining the first-person animation bone.
    a=target.xyz.astype(float);b=complete.xyz.astype(float)
    basis=lambda p:np.linalg.eigh(np.cov(p.T))[1][:,::-1]
    A,B=basis(a),basis(b);scale=np.linalg.norm(np.ptp(a,axis=0))/np.linalg.norm(np.ptp(b,axis=0))
    best=None
    for perm in itertools.permutations(range(3)):
        for signs in itertools.product((-1,1),repeat=3):
            rotation=B[:,perm]@np.diag(signs)@A.T
            if np.linalg.det(rotation)<0:continue
            points=(b-b.mean(axis=0))@rotation*scale+a.mean(axis=0)
            for _ in range(12):
                dist=((points[:,None,:]-a[None,:,:])**2).sum(axis=2);ids=dist.argmin(axis=1);err=dist[np.arange(len(b)),ids]
                mask=err<np.quantile(err,.85);p=points[mask];q=a[ids[mask]];p0=p.mean(axis=0);q0=q.mean(axis=0)
                u,_,vt=np.linalg.svd((p-p0).T@(q-q0));rot=u@np.diag([1,1,np.linalg.det(u@vt)])@vt
                points=(points-p0)@rot+q0
            dist=((points[:,None,:]-a[None,:,:])**2).sum(axis=2).min(axis=1);score=np.mean(np.sort(dist)[:int(len(dist)*.85)])
            if best is None or score<best[0]:best=(score,points)
    if best is None:raise ValueError('Unable to fit complete medic box')
    return best[1].astype('f'),complete.indices,complete.uv,complete.material

def repair(mesh,axis,center,width,correct_dark=False,grip_only=False,check_surface=False,max_y=None,correct_uv=False):
    xyz=mesh.xyz.astype(np.float64);faces=mesh.indices;tri=xyz[faces]
    centroids=tri.mean(axis=1);normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]);area=np.linalg.norm(normal,axis=1)
    signed=centroids@axis-center
    projected=np.abs(normal@axis)
    pos=projected[signed>width*.06].sum();neg=projected[signed<-width*.06].sum()
    side=1 if pos>=neg else -1
    selected=np.flatnonzero((signed*side>width*.06)&(projected>area*.30)&(area>1e-7))
    if grip_only:selected=selected[(centroids[selected,0]>135)&(centroids[selected,1]<-14)]
    if max_y is not None:
        reflected_tri=tri[selected]-2*((tri[selected]@axis-center)[:,:,None])*axis
        selected=selected[(tri[selected,:,1].max(axis=1)<max_y)&(reflected_tri[:,:,1].max(axis=1)<max_y)]
    if not len(selected):return None,[]
    reflected=centroids[selected]-2*((centroids[selected]@axis-center)[:,None])*axis
    reflected_normal=normal[selected]-2*(normal[selected]@axis)[:,None]*axis
    reflected_normal/=np.maximum(np.linalg.norm(reflected_normal,axis=1)[:,None],1e-12)
    normals=normal/np.maximum(area[:,None],1e-12)
    # Compare against nearby triangles on the destination side. Differently triangulated
    # surfaces still count as present when their nearby normals agree.
    candidates=np.flatnonzero(signed*side < -width*.03)
    if max_y is not None:candidates=candidates[tri[candidates,:,1].max(axis=1)<max_y]
    removed=[];replacements={}
    if not len(candidates):missing=selected
    else:
        tolerance=max(np.linalg.norm(np.ptp(xyz,axis=0))*.008,width*.07,.04)
        light=brightness(mesh) if correct_dark else None
        uv=mesh.uv;uv_area=np.abs((uv[:,1,0]-uv[:,0,0])*(uv[:,2,1]-uv[:,0,1])-(uv[:,1,1]-uv[:,0,1])*(uv[:,2,0]-uv[:,0,0])) if correct_uv else None
        missing=[]
        for block in np.array_split(np.arange(len(selected)),max(1,(len(selected)+79)//80)):
            delta=reflected[block,None,:]-centroids[candidates][None,:,:]
            close=np.sum(delta*delta,axis=2)<tolerance*tolerance
            aligned=np.abs(reflected_normal[block]@normals[candidates].T)>.70
            covered=close&aligned
            if check_surface:
                # A centroid-only test misses a quad split along the other diagonal.
                # Project the reflected centroid onto each candidate triangle instead.
                t=tri[candidates];u=t[:,1]-t[:,0];v=t[:,2]-t[:,0]
                rel=reflected[block,None,:]-t[None,:,0,:]
                uu=np.einsum('ij,ij->i',u,u);uvdot=np.einsum('ij,ij->i',u,v);vv=np.einsum('ij,ij->i',v,v)
                ru=np.einsum('bij,ij->bi',rel,u);rv=np.einsum('bij,ij->bi',rel,v)
                denom=np.maximum(uu*vv-uvdot*uvdot,1e-12)
                b=(ru*vv-rv*uvdot)/denom;c=(rv*uu-ru*uvdot)/denom
                plane=np.abs(np.einsum('bij,ij->bi',rel,normals[candidates]))
                covered|=aligned&(plane<tolerance*.55)&(b>=-.04)&(c>=-.04)&(b+c<=1.04)
            absent=~np.any(covered,axis=1)
            missing.extend(selected[block[absent]])
            if correct_dark:
                d2=np.sum(delta*delta,axis=2)
                ratios=area[selected[block],None]/np.maximum(area[candidates][None,:],1e-12)
                dark=(light[selected[block],None]>10)&(light[candidates][None,:]<=9)&(light[selected[block],None]>light[candidates][None,:]*2.5)&((light[selected[block],None]-light[candidates][None,:])>8)
                bad_uv=(uv_area[candidates][None,:]<1e-8)&(uv_area[selected[block],None]>1e-6) if correct_uv else False
                replace=close&aligned&(d2<(tolerance*.8)**2)&(ratios>.3)&(ratios<3)&(dark|bad_uv)
                for row in np.flatnonzero(np.any(replace,axis=1)):
                    col=np.flatnonzero(replace[row])[np.argmin(d2[row,replace[row]])]
                    dest=int(candidates[col]);value=(float(d2[row,col]),int(selected[block[row]]))
                    if dest not in replacements or value[0]<replacements[dest][0]:replacements[dest]=value
        removed=sorted(replacements)
        missing.extend(value[1] for value in replacements.values())
        missing=np.asarray(missing,dtype=int)
    missing=np.unique(missing)
    if len(missing)==0:return None,[]
    mirrored=xyz-2*((xyz@axis-center)[:,None])*axis
    indices=faces[missing][:,[0,2,1]]
    uv=mesh.uv[missing][:,[0,2,1],:]
    return (mirrored.astype('f'),indices,uv,mesh.material[missing]),sorted(set(removed))

def rear_cap(mesh,mode='rear'):
    # Weld duplicate positions only for boundary detection; retain original vertex/UVs.
    xyz=mesh.xyz.astype(float);faces=mesh.indices
    _,first,weld=np.unique(np.round(xyz/.02).astype(int),axis=0,return_index=True,return_inverse=True)
    edges=Counter(tuple(sorted((int(weld[a]),int(weld[b])))) for face in faces for a,b in zip(face,np.roll(face,-1)) if weld[a]!=weld[b])
    graph=defaultdict(list)
    for (a,b),count in edges.items():
        if count==1:graph[a].append(b);graph[b].append(a)
    seen=set();loops=[]
    for start in graph:
        if start in seen:continue
        todo=[start];component=set()
        while todo:
            node=todo.pop()
            if node in component:continue
            component.add(node);todo.extend(graph[node])
        seen.update(component)
        if len(component)<4 or any(len(graph[v])!=2 for v in component):continue
        verts=xyz[first[list(component)]]
        if isinstance(mode,tuple):
            if len(component)!=mode[1]:continue
            if np.isscalar(mode[2]):
                distance=abs(verts[:,0].mean()-mode[2])
            else:
                distance=np.linalg.norm(verts.mean(0)-mode[2])
            if distance>1.3:continue
            score=(distance,0)
        elif mode=='rear':
            if (verts[:,0].mean()-xyz[:,0].min())>np.ptp(xyz[:,0])*.05 or np.ptp(verts[:,1])<3:continue
            score=(verts[:,0].mean(),-np.ptp(verts[:,1]))
        elif mode=='barrel':
            if xyz[:,0].max()-verts[:,0].mean()>2 or np.ptp(verts[:,0])>1.3 or len(component)<6:continue
            score=(-verts[:,1].mean(),-len(component))
        elif mode=='barrel_lower':
            if xyz[:,0].max()-verts[:,0].mean()>2 or np.ptp(verts[:,0])>1.3 or len(component)<6:continue
            score=(verts[:,1].mean(),-len(component))
        elif mode=='aug_scope':
            if len(component)!=18 or abs(verts[:,0].mean()-141.9)>.3:continue
            score=(0,0)
        elif mode=='ai_barrel':
            if verts[:,0].mean()-xyz[:,0].min()>3 or np.max(np.ptp(verts,axis=0))>6 or len(component)<6:continue
            score=(verts[:,0].mean(),-len(component))
        elif mode=='aw50_scope':
            if len(component)!=26 or abs(verts[:,0].mean()+67.8)>1:continue
            score=(0,0)
        elif mode=='ai_scope':
            if not (-66<verts[:,0].mean()<-55 and len(component)>=20 and np.max(np.ptp(verts,axis=0))<10):continue
            score=(verts[:,0].mean(),-len(component))
        elif mode=='famas_grip':
            if not (115<verts[:,0].mean()<121 and -31<verts[:,1].mean()<-27 and len(component)==6):continue
            score=(verts[:,1].mean(),-len(component))
        elif mode=='optic':
            if len(component)!=21 or not 120<verts[:,0].mean()<125:continue
            score=(0,0)
        elif mode=='tar_stock':
            if not (65<verts[:,0].mean()<71 and -18<verts[:,1].mean()<-13 and len(component)==10):continue
            score=(verts[:,0].mean(),-len(component))
        else:score=(verts[:,1].mean(),-len(component))
        loops.append((*score,component))
    if not loops:return None
    component=min(loops,key=lambda x:(x[0],x[1]))[2];start=min(component);order=[start];prev=None;cur=start
    while True:
        nxt=next(v for v in graph[cur] if v!=prev)
        if nxt==start:break
        if nxt in order:return None
        order.append(nxt);prev,cur=cur,nxt
    points=xyz[first[order]];_,_,basis=np.linalg.svd(points-points.mean(axis=0),full_matrices=False)
    p=(points-points.mean(axis=0))@basis[:2].T
    cross=lambda a,b,c:(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
    signed=sum(cross(np.zeros(2),p[i],p[(i+1)%len(p)]) for i in range(len(p)))
    direction=1 if signed>0 else -1;remaining=list(range(len(order)));triangles=[]
    while len(remaining)>3:
        clipped=False
        for i,b in enumerate(remaining):
            a=remaining[i-1];c=remaining[(i+1)%len(remaining)]
            if direction*cross(p[a],p[b],p[c])<=1e-9:continue
            inside=lambda q: all(direction*cross(p[u],p[v],p[q])>=-1e-9 for u,v in ((a,b),(b,c),(c,a)))
            if any(inside(q) for q in remaining if q not in (a,b,c)):continue
            triangles.append((a,b,c));remaining.pop(i);clipped=True;break
        if not clipped:return None
    triangles.append(tuple(remaining));triangles=np.asarray(triangles,dtype=int)
    if mode=='optic':
        from weapon_panels import frame
        local=points@frame('tar21_body')
        # Map the complete beveled rim into the circular lens island.
        lens=np.column_stack((local[:,2]+33.37,3.64-local[:,1]))
        lens=np.array([.15035,.5854])+lens*.028
        return mesh.xyz,first[np.asarray(order)][triangles],lens[triangles],np.full(len(triangles),mesh.material[465],'u2')
    adjacent=[i for i,face in enumerate(faces) if any(weld[v] in component for v in face)]
    material=Counter(int(mesh.material[i]) for i in adjacent).most_common(1)[0][0]
    coords=[]
    for vertex in order:
        match=next(((i,j) for i in adjacent if int(mesh.material[i])==material for j,v in enumerate(faces[i]) if weld[v]==vertex),None)
        if match is None:match=next((i,j) for i in adjacent for j,v in enumerate(faces[i]) if weld[v]==vertex)
        coords.append(mesh.uv[match[0],match[1]])
    return mesh.xyz,first[np.asarray(order)][triangles],np.asarray(coords)[triangles],np.full(len(triangles),material,dtype=mesh.material.dtype)

def colt_slide(mesh):
    # Trace the actual stepped slide edge, omitting the raised front sight.
    xyz=mesh.xyz.astype(float)
    ring=xyz[xyz[:,0]>152.1]
    center=np.array([-8.83,-5.7])
    angle=np.arctan2(ring[:,2]-center[1],ring[:,1]-center[0])
    ring=ring[np.argsort(angle)]
    d=ring[:,1:]-center
    inner=ring.copy()
    inner[:,1:]=center+1.04*d/np.linalg.norm(d,axis=1)[:,None]
    n=len(ring);faces=[]
    for i in range(n):
        j=(i+1)%n
        faces.extend([(i,j,i+n),(j,j+n,i+n)])
    vertices=np.vstack([ring,inner])
    return vertices,np.array(faces,'u2'),None,np.zeros(len(faces),'u2')

def scope_glass(mesh,mode,material,center,radius,up):
    xyz,faces,_,materials=rear_cap(mesh,mode)
    points=xyz[np.unique(faces)].astype(float)
    origin=points.mean(0)
    normal=np.linalg.svd(points-origin,full_matrices=False)[2][-1]
    if normal[0]<0:normal=-normal
    right=np.cross(normal,up);right/=np.linalg.norm(right)
    axes=np.array([right,np.cross(normal,right)]).T
    scale=radius/np.linalg.norm((points-origin)@axes,axis=1).max()
    uv=(np.array(center)+(xyz[faces]-origin)@axes*scale)/256
    return xyz,faces,uv,np.full_like(materials,material)

def panel_texture(geometry,mesh,level=26):
    xyz,faces,_,materials=geometry
    path=Path(os.environ['RETROWAR_ASSET_ROOT'])/mesh.textures[int(materials[0])%len(mesh.textures)]
    return xyz,faces,project(xyz[faces].astype(float),path,level),materials

def reload_slide(archive,group):
    # Derive a rigid magazine translation from the support wrist relative
    # to the weapon hand. The source clips have no separate ejection track.
    clip,start,end={'DC_FAMAS':('famas_all_c02',15,37),
        'DC_TAR_21':('tar21_all_c02',15,37),'DG_AUG':('aug_all_c02',29,52)}[group]
    duration,t=archive.motion(clip)
    left=archive.lookup['bip01_l_hand'];right=archive.lookup['bip01_r_hand']
    wrist=(np.linalg.inv(t[right])@t[left]@archive.bind[left])[:,:3,3]
    keys=[]
    for i in range(start,end+1):
        u=(i-start)/(end-start)
        off=wrist[i]-(wrist[start]*(1-u)+wrist[end]*u)
        # Keep the magazine in its guide until it clears the receiver.
        depth=max(0.,float(-off[1]))
        side=min(1.,depth/16)
        delta=[float(off[0])*side*.5,-depth,float(off[2])*side*.4]
        keys.append([round(i*duration/(len(t[0])-1),6),*[round(v,5) for v in delta]])
    # Reuse the closed support-hand grasp. The other clips contain an
    # open palm or a reach for an absent magazine during the transfer.
    _,ref=archive.motion('famas_all_c02')
    local=np.linalg.inv(ref[right,15])@ref[:,15]
    theta=.29 if group=='DG_AUG' else 0
    c,s=np.cos(theta),np.sin(theta)
    mount=np.eye(4);mount[:3,:3]=[[c,0,-s],[0,1,0],[s,0,c]]
    center,shift={'DC_FAMAS':([101.5,-27.7,-14.5],[1,-4,-.5]),
        'DG_AUG':([103.6,-22.8,-18.1],[-1,-10,-1]),
        'DC_TAR_21':([96.7,-25.6,-16.8],[3,-9,0])}[group]
    mount[:3,3]=np.add(center,shift)-mount[:3,:3]@[101.5,-27.7,-14.5]
    grip={str(i):(mount@local[i])[:3].flatten().round(7).tolist() for i in [*range(20,41),47]}
    return {'clip':clip,'keys':keys,'grip':grip,'blend':.15}

def main():
    parser=argparse.ArgumentParser(description='Reconstruct missing first-person weapon faces from the original mesh archive.')
    parser.add_argument('--root',type=Path,default=Path(__file__).parent/'Filtered-RetroWar-Assets')
    parser.add_argument('--output',type=Path)
    parser.add_argument('--preview-dir',type=Path)
    parser.add_argument('--update',action='store_true',help='Update an existing repair directory created by this tool')
    args=parser.parse_args();root=args.root.resolve()
    if not (root/'Animation/1st_motion01.chf').is_file():raise FileNotFoundError(root/'Animation/1st_motion01.chf')
    os.environ['RETROWAR_ASSET_ROOT']=str(root)
    from assets import ARCHIVES
    archive=ARCHIVES['first']
    if args.output:
        out=args.output.resolve()
        if out.exists() and any(out.iterdir()) and not (args.update and (out/'repair-report.json').is_file()):
            raise FileExistsError(f'Output directory is not empty: {out}')
    else:
        out=root/'Repaired-Weapons'
        sequence=2
        while out.exists():
            out=root/f'Repaired-Weapons-{sequence}'
            sequence+=1
    out.mkdir(parents=True,exist_ok=True)
    if args.preview_dir:args.preview_dir.mkdir(parents=True,exist_ok=True)
    padded=clean_aw(root,out,args.preview_dir)
    aw_path=Path(os.path.relpath(padded,root)).as_posix()
    famas_stock_path=Path(os.path.relpath(lift_famas_stock_shadows(root,out,args.preview_dir),root)).as_posix()
    g36_stock_file,g36_stock_faces,g36_stock_uv=g36_stock_seams(root,out,args.preview_dir)
    g36_stock_path=Path(os.path.relpath(g36_stock_file,root)).as_posix()
    summary={};rig=[{'parent':int(parent),'local':local[:3].flatten().tolist(),'inverse':inverse[:3].flatten().tolist()} for parent,local,inverse in zip(archive.parents,archive.local,archive.inverse)]
    (out/'skeleton.json').write_text(json.dumps(rig,separators=(',',':')),encoding='utf8')
    groups={name:archive.groups[name] for name in WEAPONS if name not in ORIGINAL_ONLY}
    for group,names in groups.items():
        meshes=[archive.meshes[n.lower()] for n in names]
        if not meshes:summary[group]={'status':'no first-person geometry'};continue
        named_shells=[mesh for mesh in meshes if 'body' in mesh.name.lower() and len(mesh.indices)>=100]
        body=(max(named_shells,key=lambda mesh:len(mesh.indices)) if named_shells else
              meshes[0] if group=='DJ_JAVELIN' else max(meshes,key=lambda mesh:len(mesh.indices)))
        shells=named_shells or [body]
        magazines=[mesh for mesh in meshes if re.search(r'(?:^|_)mag(?:_|$|[0-9])',mesh.name,re.I) and len(mesh.indices)>=8]
        for magazine in magazines:
            if magazine not in shells:shells.append(magazine)
        axis,center,width=plane_for(body)
        additions=[];records=[];stats=Counter()
        folder=out/group;folder.mkdir(exist_ok=True)
        mtl=[];obj=['mtllib materials.mtl'];vertex_offset=0;uv_offset=0
        for mesh in meshes:
            # Reflect the shell and magazines. Controls, scopes, and attachments retain
            # their original shapes and each repaired part keeps its own animation binding.
            preserve=group in ('DP_SWITCH_C4','DM_K400_GRENADE','DJ_PZF_3','DJ_RPG_7','DI_WINCHESTER_1300') or (group=='DG_AI_AW' and mesh is body)
            # The AW50F magazine is complete. Its opposite face uses the
            # other diagonal, so triangle-level matching would duplicate it.
            if group=='DG_AW50F' and mesh.name.lower()=='aw50f_mag':preserve=True
            if mesh.name.lower() in ('p90_mag','g36_mag','l85a1_body','m249_body','m249_mag','g36c','dragunov_body'):preserve=True
            replacement_textures=mesh.textures
            if group=='DV_MEDIC_BOX' and mesh is body:
                complete=ARCHIVES['third'].meshes['medicbox']
                result=fit_complete_mesh(mesh,complete);removed=list(range(len(mesh.indices)));replacement_textures=complete.textures
            elif group=='DD_G36C' and mesh is body:
                result,removed=None,[]
            elif group=='DC_XM8':
                result,removed=xm8_sides(mesh) if mesh is body else None,[]
            elif group in ('DC_TAR_21','DF_TMP9') and mesh is body:
                result,removed=sides(mesh)
            elif mesh in shells and not preserve:
                mesh_axis,mesh_center,mesh_width=(axis,center,width) if mesh is body or (group=='DF_MP7A1' and mesh.name.lower()=='mp7_1st_hand') else plane_for(mesh)
                protected_top={'DC_FAMAS':-6,'DC_TAR_21':-7,'DF_TMP9':-12}.get(group) if mesh is body else None
                result,removed=repair(mesh,mesh_axis,mesh_center,mesh_width,correct_dark=group in ('DC_FAMAS','DD_G36C','DE_G36','DC_TAR_21','DF_MP7A1','DF_TMP9','DF_P90'),check_surface=group in ('DC_FAMAS','DD_G36C','DC_L85A1','DV_MEDIC_BOX','DF_MP7A1','DF_P90','DC_TAR_21','DF_TMP9'),max_y=protected_top,correct_uv=group=='DC_FAMAS' and mesh is body)
                if group=='DG_AUG' and mesh is body and result is not None:
                    points,faces,coords,materials=result
                    original=mesh.xyz[faces]
                    keep=~((original[:,:,0].min(1)>146)&(original[:,:,1].min(1)<-19)&(original[:,:,0].max(1)<153))
                    result=points,faces[keep],coords[keep],materials[keep]
                if group=='DC_FAMAS' and mesh is body:
                    patch,uv_removed=repair_collapsed_uv(mesh,axis,center,set(removed),-6)
                    if patch:
                        if result:
                            points,faces,coords,materials=result;offset=len(points)
                            result=(np.concatenate((points,patch[0])),np.concatenate((faces,patch[1]+offset)),np.concatenate((coords,patch[2])),np.concatenate((materials,patch[3])))
                        else:result=patch
                        removed=sorted(set(removed+uv_removed))
                    if result:
                        points,faces,coords,materials=map_added_uv(result)
                        # The source grip has both sides. A mirrored face here
                        # crossed the rim and protruded through its bottom.
                        keep=points[faces][:,:,1].min(axis=1)>-27
                        # Preserve the complete trigger guard and the muzzle fitting.
                        local=points[faces]@frame('famas_body')
                        keep&=~((local[:,:,1].mean(1)<-17)&(local[:,:,0].mean(1)>118)&(local[:,:,0].mean(1)<130))
                        keep&=local[:,:,0].mean(1)<153
                        keep&=local[:,:,0].min(1)>70
                        removed=[]
                        result=points,faces[keep],coords[keep],materials[keep]
            else:
                result=None;removed=[]
            # Generic whole-body reflection can put a second copy of a stock
            # or hammer through the original. Protect these regions by source face.
            if mesh is body and group in ('DF_MP7A1','DC_L85A1','DG_DRAGUNOV_SVD','DB_COLT','DG_AW50F','DG_AUG'):
                src=mesh.xyz[mesh.indices]
                if group=='DF_MP7A1':
                    protected=(src[:,:,1].min(1)<-23)|((src@frame('mp7_1st_body'))[:,:,1].max(1)>3.4)
                    # The right upper receiver already has its own angled side
                    # wall. A mirrored copy of these faces cuts across it.
                    protected[[749,812]]=True
                elif group=='DC_L85A1':protected=(src[:,:,1].min(1)<-12)|((src[:,:,1].min(1)<10)&(src[:,:,2].max(1)>-15))
                elif group=='DG_DRAGUNOV_SVD':protected=(src[:,:,1].min(1)<15)|(src[:,:,2].max(1)>-9)
                elif group=='DB_COLT':protected=(src[:,:,0].min(1)<125)&(src[:,:,1].max(1)>-14)
                elif group=='DG_AW50F':
                    protected=(src[:,:,0].min(1)<-52)&(src[:,:,2].max(1)>-6)
                    # The fore-end already has both side walls and a floor.
                    protected[next(ids for ids in components(mesh) if ids[0]==2003)]=True
                else:protected=src[:,:,0].min(1)<78
                if group in ('DF_MP7A1','DC_L85A1'):
                    first=1383 if group=='DF_MP7A1' else 1746
                    protected[next(ids for ids in components(mesh) if ids[0]==first)]=True
                removed=[i for i in removed if not protected[i]]
                if result:
                    points,faces,coords,mats=result
                    keep_faces={tuple(sorted(f)) for f in mesh.indices[~protected]}
                    keep=np.array([tuple(sorted(f)) in keep_faces for f in faces],bool)
                    result=points,faces[keep],coords[keep],mats[keep]
            if group=='DF_MP7A1' and mesh is body and result:
                # The PCA mirror tilts inward along the rail. Use the actual
                # receiver plane between the two edges of the source floor.
                xyz,faces,uv,materials=result
                basis=frame(mesh.name.lower())
                q=mesh.xyz@basis
                reflected=q.copy()
                reflected[:,2]=q[786,2]+q[954,2]-q[:,2]
                rail=(q[:,0]>121.65)&(q[:,1]<0)&(q[:,1]>-5.1)
                rail[[724,769,771,772]]=True
                xyz[rail]=reflected[rail]@np.linalg.inv(basis)
                # Replace the offset lip with the continuous authored roof
                # edge. Join the lower corners to the existing floor.
                keep_lip=~np.isin(faces,[768,770,722]).any(1)
                xyz[[769,723,374,376,720,732,382]]=mesh.xyz[[733,736,736,786,786,791,790]]
                # The rear side was a single triangle stopping short of
                # the roof. Split the panel along the actual back edge.
                rear_face=np.flatnonzero((faces==[744,784,777]).all(1))
                if len(rear_face)!=1:raise ValueError('Unexpected MP7 rear panel')
                j=rear_face[0]
                xyz[980]=mesh.xyz[980]
                faces[j,1]=980
                # Mirror the rail around its own top edge. The general
                # receiver reflection leaves the forward half of its wall out.
                rail_ids=[11,12,17,139,138,16]
                rail_local=q[rail_ids].copy()
                rail_local[:,2]=q[10,2]+q[138,2]-rail_local[:,2]
                xyz[rail_ids]=rail_local@np.linalg.inv(basis)
                xyz[[138,16]]=mesh.xyz[[10,15]]
                result=xyz,faces[keep_lip],uv[keep_lip],materials[keep_lip]
            cap=rear_cap(mesh) if mesh is body and group in ('DC_FAMAS','DD_G36C','DE_G36','DI_WINCHESTER_1300') else None
            if group=='DF_P90' and mesh is body and result:
                pts,ff,uvs,mm=result
                loc=pts[ff]@frame('p90_body')
                keep=~((loc[:,:,1].max(1)>-14)&(loc[:,:,0].max(1)>115))
                result=pts,ff[keep],uvs[keep],mm[keep]
                removed=[i for i in removed if (mesh.xyz[mesh.indices[i]]@frame('p90_body'))[:,1].max()<=-14]
            if group=='DC_FAMAS' and mesh.name.lower()=='famas_mag':cap=rear_cap(mesh,'magazine')
            if group=='DB_COLT' and mesh.name.lower()=='colt_body':cap=rear_cap(mesh,'barrel')
            if group=='DF_P90' and mesh.name.lower()=='p90_body':cap=rear_cap(mesh,'barrel')
            if group=='DF_MP7A1' and mesh.name.lower()=='mp7_1st_body':cap=rear_cap(mesh,'barrel')
            if group=='DG_AI_AW' and mesh.name.lower()=='awm_body':cap=rear_cap(mesh,'ai_barrel')
            if mesh is body and group in ('DC_M4A1','DG_AUG','DC_TAR_21','DH_M249','DC_AK47'):
                cap=rear_cap(mesh,'barrel')
                if cap is None:raise ValueError('Missing muzzle rim '+group)
            if cap:cap=panel_texture(cap,mesh,14 if group in ('DC_M4A1','DG_AUG','DC_TAR_21','DB_COLT','DF_MP7A1','DF_P90','DG_AI_AW','DC_AK47') else 24)
            if cap and group=='DC_FAMAS' and mesh is body:
                # Map the buttplate face continuously into a dark graphite strip.
                # The stock side faces keep their existing UV coordinates.
                xyz,faces,_,materials=cap
                corners=xyz[faces].astype(float)
                points=corners.reshape(-1,3)
                pad_center=points.mean(0)
                axes=np.linalg.svd(points-pad_center,full_matrices=False)[2][:2]
                xy=(corners-pad_center)@axes.T
                lo=xy.min((0,1));hi=xy.max((0,1))
                uv=([57,190]+(xy-lo)/(hi-lo)*[59,9])/256
                cap=xyz,faces,uv,np.zeros_like(materials)
            lower_cap=rear_cap(mesh,'barrel_lower') if group=='DB_COLT' and mesh.name.lower()=='colt_body' else None
            if lower_cap:lower_cap=panel_texture(lower_cap,mesh,25)
            extras=[]
            if mesh is body:
                if group=='DF_MP7A1' and result:
                    # Fold the small control's open rim around its bottom
                    # and back. A diagonal fan cuts across the painted face.
                    back=q[[988,987]].copy()
                    back[:,1]=q[[806,805],1]
                    a=len(q);b=a+1
                    points=np.vstack([mesh.xyz,back@np.linalg.inv(basis)]).astype('f')
                    rim=np.array([[399,396,7],[7,397,806],[7,806,a],
                                  [a,806,807],[a,807,805],[a,805,b],
                                  [b,805,804],[b,804,987],[b,987,988],
                                  [b,988,a],[a,988,401],[a,401,399],[a,399,7]],'u2')
                    extras.append(('left receiver seam',panel_texture(
                        (points,rim,None,np.zeros(len(rim),'u2')),mesh,24)))
                    # Close the left shoulder up to the narrow top ledge.
                    left=np.array([[728,722,740],[740,722,744],[744,722,769],
                                   [744,769,724],[731,728,740],[731,740,767]],'u2')
                    extras.append(('left shoulder',panel_texture(
                        (mesh.xyz,left,None,np.zeros(len(left),'u2')),mesh,38)))
                    # Match the authored rail triangle on the opposite side.
                    extras.append(('right rail wall',(result[0],np.array([[11,17,12]],'u2'),
                        mesh.uv[[30]][:,[0,2,1]],mesh.material[[30]])))
                    # Join the step between the two original roof panels,
                    # then connect its lower edge to the mirrored side.
                    xyz=result[0].copy()
                    xyz[[733,734,983,982]]=mesh.xyz[[733,734,983,982]]
                    rear=np.array([[733,734,983],[733,983,982],
                                   [733,982,744],[733,744,724],[982,980,744],[983,734,731]],'u2')
                    step=panel_texture((xyz,rear,None,np.zeros(len(rear),'u2')),mesh,32)
                    extras.append(('right receiver step',step))
                    # Follow the inset around the forward corner and under
                    # the rail. Do not span the vent or the trigger opening.
                    rim=np.array([[378,726,377],[377,726,720],[726,378,380],[726,380,725],
                                  [725,380,727],[727,380,379],
                                  [727,379,375],[727,375,374]],'u2')
                    extras.append(('right rail seam',panel_texture(
                        (result[0],rim,None,np.zeros(len(rim),'u2')),mesh,32)))
                openings={
                    'DC_L85A1':[('muzzle end',8,(-31.53,89.34,-13.72),14),
                                 ('fore-end front',10,(-23.94,70.14,-15.01),48)],
                    'DF_MP7A1':[('left vent backing',4,(141.43,-14.98,-6.4),25),
                                ('left trigger-side corner',6,(124.81,-15.25,-9.75),32),
                                ('grip mount underside',8,(120.57,-16.93,-8.7),25),
                                ('front grip shoulder underside',9,(143.49,-19.19,-4.09),30)]
                }
                for label,count,center,level in openings.get(group,[]):
                    surface=rear_cap(mesh,('rim',count,center))
                    if surface is None:raise ValueError(f'Missing {group} {label} rim')
                    if label in ('left trigger-side corner','grip mount underside'):
                        xyz,faces,uv,materials=surface
                        welded=np.rint(xyz*1000).astype(int)
                        def face_edges(face):
                            corners=list(map(tuple,welded[face]))
                            return [tuple(sorted((a,b))) for a,b in zip(corners,corners[1:]+corners[:1])]
                        original=weld_roundoff(mesh.xyz,np.delete(mesh.indices,removed,axis=0),Counter())
                        used=Counter(e for face in original for e in face_edges(face))
                        selected=[]
                        for face in faces:
                            edges=face_edges(face)
                            selected.append(all(used[e]<2 for e in edges))
                            if selected[-1]:used.update(edges)
                        surface=xyz,faces[selected],uv[selected],materials[selected]
                    extras.append((label,panel_texture(surface,mesh,level)))
            def patch_at(label,targets,faces,material=0,level=30):
                corners=np.linalg.norm(mesh.xyz[:,None]-np.array(targets),axis=2).argmin(0)
                data=(mesh.xyz,corners[np.array(faces)],None,np.full(len(faces),material,'u2'))
                extras.append((label,panel_texture(data,mesh,level)))
            if mesh.name.lower()=='p90_mag':
                patch_at('magazine base',[(107.57,-10.05,-12.54),(109.46,-10.29,-17.76),(139.77,-6.76,-6.94),(137.88,-6.52,-1.72),(139.47,-3.34,-7.21),(137.58,-3.1,-1.99)],[(0,1,2),(0,2,3),(3,2,4),(3,4,5)],2)
            if mesh is body and group in ('DG_AUG','DC_TAR_21'):
                aug=group=='DG_AUG'
                ids=next(ids for ids in components(mesh) if ids[0]==(863 if aug else 2280))
                removed=sorted(set(removed).union(map(int,ids)))
                extras.append(('detachable magazine',(mesh.xyz,mesh.indices[ids],mesh.uv[ids],mesh.material[ids])))
                if aug:
                    if result:
                        pts,ff,uvs,mm=result
                        src={tuple(sorted(f)) for f in mesh.indices[ids]}
                        keep=np.array([tuple(sorted(f)) not in src for f in ff])
                        result=pts,ff[keep],uvs[keep],mm[keep]
                    # Copy the six textured wall triangles onto the opposite
                    # rim. Match the archive's seam vertices, not a guessed box.
                    donor=np.arange(1092,1098)
                    target=mesh.xyz[mesh.indices[donor]]+[-1.10,-.14,1.93]
                    pool=np.unique(mesh.indices[ids])
                    nearest=np.linalg.norm(mesh.xyz[pool,None]-target.reshape(-1,3),axis=2).argmin(0)
                    dest=pool[nearest].reshape(-1,3)
                    extras.append(('detachable magazine wall',(mesh.xyz,dest[:,::-1],mesh.uv[donor,::-1],mesh.material[donor])))
            if mesh.name.lower()=='m249_mag':
                targets=np.array([(145.41,-35.52,6.08),(145.7,-23.27,7.89),(146.3,-16.41,1.38),(147.07,-14.59,-11.29),(146.14,-31.2,-13.79)])
                ids=np.linalg.norm(mesh.xyz[:,None]-targets,axis=2).argmin(0)
                ff=np.array([(0,1,2),(0,2,4),(4,2,3)])
                uv=np.array([(45,249),(45,179),(83,146),(161,146),(161,249)])/256.
                extras.append(('ammo box side',(mesh.xyz,ids[ff],uv[ff],np.full(3,2,'u2'))))
                patch_at('ammo box floor',[(134.8,-35.17,5.45),targets[0],targets[4],(136.45,-30.89,-14.36),(136.22,-31.83,-17.55)],[(0,1,2),(0,2,3),(0,3,4)],2,42)
            if mesh is body and group=='DH_M249':
                for size,x,label in [(12,173.7,'shroud front'),(11,182.6,'front lug'),(5,186.8,'lower tube end'),(12,182.7,'sight support')]:
                    surface=rear_cap(mesh,('front',size,x))
                    if surface:extras.append((label,panel_texture(surface,mesh)))
            if mesh is body and group=='DD_G36C':
                patch_at('grip base',[(115.78,-27.6,-11.97),(120.45,-30.1,-11.28),(121.32,-31.33,-9.4),(119.77,-30.42,-7.81),(115.09,-27.92,-8.5),(114.28,-27.63,-10.45)],[(0,1,2),(0,2,3),(0,3,4),(0,4,5)])

            if mesh is body and group in ('DF_MP7A1','DC_L85A1'):
                if group=='DF_MP7A1':
                    ids,shell=paired_shell(mesh,1383,frame('mp7_1st_body')[:,2],-32.55)
                    label='grip shell'
                else:
                    _,left,right=mesh.xyz[mesh.indices[509]].astype(float)
                    normal=left-right
                    normal/=np.linalg.norm(normal)
                    ids,shell=paired_shell(mesh,1746,normal,normal@((left+right)/2)+.05)
                    label='cheek rest'
                removed=sorted(set(removed).union(map(int,ids)))
                extras.append((label,shell))
            if group=='DG_AW50F' and mesh is body:
                # Close the four exposed edges below the barrel. Use the
                # matching olive panel beyond the last fastener on the atlas.
                rim=np.array([1380,1378,1386,1382],'u2')
                panel=np.array([[0,1,2],[0,2,3]],'u2')
                patch=np.array([[315,302],[315,322],[298,322],[298,302]],'f')/512
                extras.append(('fore-end front',(mesh.xyz,rim[panel],patch[panel],np.zeros(2,'u2'))))
                glass=scope_glass(mesh,'aw50_scope',0,(40.7,119.2),14.6,[0,0,1])
                xyz,faces,uv,materials=glass
                ids,local=np.unique(faces.flatten(),return_inverse=True)
                outer=xyz[ids].astype(float);lens_center=outer.mean(0)
                normal=np.linalg.svd(outer-lens_center,full_matrices=False)[2][-1]
                if normal[0]>0:normal=-normal
                inner=lens_center+(outer-lens_center)*.91-normal*.16
                local=local.reshape(-1,3).astype('u2')
                edges=Counter(tuple(sorted((a,b))) for f in local for a,b in zip(f,np.roll(f,1)))
                n=len(ids)
                rim=np.array([face for (a,b),count in edges.items() if count==1 for face in [(a,b,b+n),(a,b+n,a+n)]],'u2')
                extras.append(('scope bezel',panel_texture((np.vstack([outer,inner]),rim,None,np.zeros(len(rim),'u2')),mesh,21)))
                extras.append(('scope front',(inner,local,uv,materials)))
            if group=='DG_AUG' and mesh is body:
                extras.append(('stock end',panel_texture(rear_cap(mesh),mesh,55)))
            if group=='DB_COLT' and mesh.name.lower()=='colt_trigger02':
                # Close the hammer on its own joint, clear of the slide.
                targets=np.array([[121.25,-12.02,-7.41],[121.31,-11.93,-8.47],
                                  [123.02,-10.93,-8.28],[122.96,-11.02,-7.22]])
                corners=np.linalg.norm(mesh.xyz[:,None]-targets,axis=2).argmin(0)
                end=(mesh.xyz,corners[[[0,1,2],[0,2,3]]],None,np.zeros(2,'u2'))
                extras.append(('hammer base',panel_texture(end,mesh,30)))
            if group=='DD_G36C' and mesh is body:
                # Match the missing grip wall to the opposite authored faces.
                local=mesh.xyz@frame('g36c')
                source=mesh.indices[[1199,1200]]
                target=local[source].copy()
                target+=np.array([-.04,.095,3.55])
                matched=np.linalg.norm(local[:,None]-target.reshape(-1,3),axis=2).argmin(0).reshape(-1,3)
                extras.append(('grip wall',(mesh.xyz,matched[:,::-1],mesh.uv[[1199,1200],::-1],mesh.material[[1199,1200]])))
            if group=='DD_G36C' and mesh is body:
                extras.append(('muzzle end',panel_texture(rear_cap(mesh,'barrel'),mesh,14)))
                for size,x,label in [(5,143,'magazine well'),(4,115,'stock hinge'),(4,136.7,'trigger recess')]:
                    surface=rear_cap(mesh,('front',size,x))
                    if surface:extras.append((label,panel_texture(surface,mesh)))
            if group=='DF_TMP9' and mesh is body:
                local=mesh.xyz@frame('tmp9')
                donor=[1325,1326]
                target=local[mesh.indices[donor]].copy()
                target[:,:,2]=-30.857
                matched=np.linalg.norm(local[:,None]-target.reshape(-1,3),axis=2).argmin(0).reshape(-1,3)
                extras.append(('rail right wall',(mesh.xyz,matched[:,::-1],mesh.uv[donor,::-1],mesh.material[donor])))
            if group=='DC_M4A1' and mesh is body:
                extras.append(('stock end',panel_texture(rear_cap(mesh),mesh)))
            if group=='DG_AUG' and mesh is body:
                extras.append(('scope front',scope_glass(mesh,'aug_scope',0,(211.5,185.5),39,[0,1,0])))
            if mesh is body:
                for label,surface in panels(mesh):
                    if group=='DF_MP7A1' and label=='rail bevel':
                        xyz,faces,uv,mats=surface
                        xyz[[0,2,4]]=mesh.xyz[[138,11,12]]
                        xyz[[1,3,5]]=result[0][[138,11,12]]
                        extras.append((label,panel_texture(surface,mesh,32)))
                    elif group=='DF_MP7A1' and label in ('receiver front','receiver cheek','chin bevel'):
                        xyz,faces,uv,mats=surface
                        side=result[0]
                        if label=='receiver front':
                            xyz[[5,7,9]]=side[[374,1,4]]
                        elif label=='receiver cheek':
                            # The aligned side already supplies the lower two
                            # faces. Only the upper corner is still missing.
                            surface=(side,np.array([[374,2,1]],'u2'),None,mats[:1])
                        else:
                            xyz[:2]=side[[382,4]]
                        extras.append((label,panel_texture(surface,mesh,30)))
                    elif group=='DF_MP7A1' and label in ('guard return','trigger return'):
                        xyz,faces,uv,materials=surface
                        rim=(uv==0).all(axis=(1,2))
                        uv[rim]=project(xyz[faces[rim]].astype(float),root/mesh.textures[0],30)
                        extras.append((label,surface))
                    elif group=='DF_MP7A1' and label=='left underside bevel':
                        extras.append((label,panel_texture(surface,mesh,35)))
                    elif group=='DF_TMP9' and label.startswith('muzzle '):
                        level={'muzzle lip':44,'muzzle recess':19,'muzzle recess backing':5}[label]
                        extras.append((label,panel_texture(surface,mesh,level)))
                    elif group=='DF_MP7A1' and label.endswith('sight right wall'):
                        # Reuse the opposite side's atlas island by matching
                        # local horizontal and vertical positions at each corner.
                        donor=[78,79] if label.startswith('front') else [596,597]
                        xyz,faces,_,materials=surface
                        xy=(xyz@frame('mp7_1st_body'))[:,:2]
                        src=xy[mesh.indices[donor]].reshape(-1,2)
                        match=np.linalg.norm(xy[faces][:,:,None]-src,axis=-1).argmin(2)
                        uv=mesh.uv[donor].reshape(-1,2)[match]
                        extras.append((label,(xyz,faces,uv,materials)))
                    else:
                        extras.append((label,panel_texture(surface,mesh)))
                if group=='DF_P90':
                    # The other side has an unpainted circular recess.
                    ids=next(ids for ids in components(mesh) if ids[0]==613)
                    basis=frame('p90_body')
                    q=mesh.xyz@basis
                    q[:,2]=-103.26-q[:,2]
                    extras.append(('right fastener',((q@np.linalg.inv(basis)).astype('f'),mesh.indices[ids,::-1],mesh.uv[ids,::-1],mesh.material[ids])))
                if group=='DC_TAR_21':
                    optic=rear_cap(mesh,'optic')
                    if optic is None:raise ValueError('TAR 21 optic rim missing')
                    extras.append(('optic glass',optic))
            for wanted,mode,label in [('DC_FAMAS','famas_grip','grip bottom cap'),('DC_TAR_21','tar_stock','stock cap')]:
                if group==wanted and mesh is body:
                    boundary=rear_cap(mesh,mode)
                    if boundary:extras.append((label,panel_texture(boundary,mesh)))
            if group=='DG_AI_AW' and mesh is body:
                scope=scope_glass(mesh,'ai_scope',1,(215.5,185),38,[0,0,1])
                if scope:extras.append(('scope front cap',scope))
            if group=='DB_COLT' and mesh.name.lower()=='colt_reload':
                panel=colt_slide(mesh)
                if panel:extras.append(('front panel',panel_texture(panel,mesh,32)))
            exported=mesh.export();exported.pop('normal',None)
            exported['bone']=archive.lookup.get(mesh.parent.lower(),-1)
            exported['skin']=[[int(b),ids.tolist(),w.round(6).tolist()] for b,(ids,w) in mesh.weights.items()]
            keep=np.ones(len(mesh.indices),dtype=bool);keep[removed]=False
            if removed:exported.update(idx=encode(mesh.indices[keep],'<u2'),uv=encode(mesh.uv[keep],'<f4'),material=encode(mesh.material[keep],'<u2'))
            records.append(exported)
            coords=mesh.uv.copy();mats=mesh.material.copy()
            if mesh.name.lower()=='m249_mag':
                # The end panel in minimi_3 is a narrow green metal plate.
                q=mesh.xyz[mesh.indices[:4]]
                coords[:4]=np.stack([188+(q[:,:,0]-134.8)*5.5,151-(q[:,:,1]+22.3)*7],axis=2)/256
                mats[:4]=2
            if group=='DC_FAMAS' and mesh is body:
                # The source maps half of the rear rubber pad to a black patch.
                ids=next(ids for ids in components(mesh) if ids[0]==496)
                mats[ids]=0
                t=mesh.xyz[mesh.indices[ids]].astype(float)
                pad_uv=project(t,root/mesh.textures[0],24)
                lo=pad_uv.min((0,1));hi=pad_uv.max((0,1))
                coords[ids]=([57,190]+(pad_uv-lo)/(hi-lo)*[59,9])/256
                for first in (4,631):
                    ids=next(ids for ids in components(mesh) if ids[0]==first)
                    ids=ids[brightness(mesh)[ids]<18]
                    if len(ids):
                        coords[ids]=project(mesh.xyz[mesh.indices[ids]],root/mesh.textures[0],37)
                        mats[ids]=0
            if group=='DF_MP7A1' and mesh is body:
                for ids in ([822,824,823,821],[3,2],list(range(36,48))):
                    coords[ids]=project(mesh.xyz[mesh.indices[ids]],root/mesh.textures[0],35)
                    mats[ids]=0
            if group=='DD_G36C' and mesh is body:
                # Restore side artwork in place. Copy the UV transform only,
                # keeping the original stock, grip, controls and rail geometry.
                local=mesh.xyz[mesh.indices]@frame('g36c')
                lum=brightness(mesh)
                for ids in components(mesh):
                    if ids[0] in (900,1039):
                        # Continuous graphite panel, clear of the silver trim.
                        x,y,z=local[ids].transpose(2,0,1)
                        coords[ids]=np.stack([19+4.9*(x-71)+.24*(z+29),
                                              61-.94*(y+6)+.19*(z+29)],axis=2)/256
                        mats[ids]=1
                    if ids[0]!=623:continue
                    donor=[1179,630,841,840,1180]
                    xy=local[donor,:,:2].reshape(-1,2)
                    fit=np.linalg.lstsq(np.c_[xy,np.ones(len(xy))],coords[donor].reshape(-1,2),rcond=None)[0]
                    target=ids[lum[ids]<6]
                    q=local[target]
                    normal=np.cross(q[:,1]-q[:,0],q[:,2]-q[:,0])
                    target=target[np.abs(normal).argmax(1)==2]
                    mapped=local[target,:,:2]@fit[:2]+fit[2]
                    coords[target]=mapped;mats[target]=1
                ids=[14,15,16,17,24,25]
                coords[ids]=project(mesh.xyz[mesh.indices[ids]],root/mesh.textures[0],38)
                mats[ids]=0
            if group=='DB_COLT' and mesh is body:
                # Retain the recessed frame surface beneath the moving hammer.
                for i in [246,248,250]:
                    coords[i:i+2]=project(mesh.xyz[mesh.indices[i:i+2]].astype(float),root/mesh.textures[0],35)
            if group=='DG_DRAGUNOV_SVD' and mesh is body:
                # Continue the authored leather strip around the right wall.
                for i in (1460,1461):
                    q=mesh.xyz[mesh.indices[i]]
                    coords[i,:,0]=(174+(q[:,2]+15.55)*7)/256
                    coords[i,:,1]=(10+(13.5-q[:,1])*7.5)/256
            if group=='DF_P90' and mesh is body:
                # Match the right sight support to its authored left atlas island.
                local=mesh.xyz[mesh.indices]@frame('p90_body')
                donor=[277,278,281,282,283,295,296,297,298]
                xy=local[donor,:,:2].reshape(-1,2)
                fit=np.linalg.lstsq(np.c_[xy,np.ones(len(xy))],coords[donor].reshape(-1,2),rcond=None)[0]
                ids=np.arange(731,746)
                coords[ids]=local[ids,:,:2]@fit[:2]+fit[2];mats[ids]=0
                # Raised plate has its own UV island above the support.
                face=local[559:561]
                coords[559:561]=np.stack([40+(face[:,:,0]-117)*8,25-(face[:,:,1]+10.15)*8.6],axis=2)/256
                mats[559:561]=0
                for i in [561,562,563,564,567,568]:
                    coords[i]=project(mesh.xyz[mesh.indices[i:i+1]],root/mesh.textures[0],32)[0]
                    mats[i]=0
            base_xyz=mesh.xyz
            if group=='DC_L85A1' and mesh is body:
                # Straighten the outside of the pad without moving its stock seam.
                base_xyz=mesh.xyz.copy()
                rear=next(i for i in components(mesh) if i[0]==1700)
                vertices=np.unique(mesh.indices[rear])
                direction=np.cross([0,0,1],normal)
                direction/=np.linalg.norm(direction)
                depth=base_xyz[vertices]@direction
                outer=depth<-21
                base_xyz[vertices[outer]]+=np.outer(-22.45-depth[outer],direction)
                exported['xyz']=encode(base_xyz,'<f4')
            geometries=[(base_xyz,mesh.indices[keep],coords[keep],mats[keep],mesh.textures)]
            if result:
                xyz,faces,uv,materials=result
                part={**exported,'name':mesh.name+' (reconstructed side)','sourceName':mesh.name,'removedFaces':removed,'xyz':encode(xyz,'<f4'),'idx':encode(faces,'<u2'),'uv':encode(uv,'<f4'),'material':encode(materials,'<u2'),'textures':replacement_textures}
                additions.append(part);records.append(part);geometries.append((*result,replacement_textures))
            if cap:
                xyz,faces,uv,materials=cap
                part={**exported,'name':mesh.name+' (rear cap)','xyz':encode(xyz,'<f4'),'idx':encode(faces,'<u2'),'uv':encode(uv,'<f4'),'material':encode(materials,'<u2')}
                additions.append(part);records.append(part);geometries.append((*cap,mesh.textures))
            if lower_cap:
                xyz,faces,uv,materials=lower_cap
                part={**exported,'name':mesh.name+' (lower muzzle cap)','xyz':encode(xyz,'<f4'),'idx':encode(faces,'<u2'),'uv':encode(uv,'<f4'),'material':encode(materials,'<u2')}
                additions.append(part);records.append(part);geometries.append((*lower_cap,mesh.textures))
            for label,extra in extras:
                xyz,faces,uv,materials=extra
                part={**exported,'name':mesh.name+' ('+label+')','xyz':encode(xyz,'<f4'),'idx':encode(faces,'<u2'),'uv':encode(uv,'<f4'),'material':encode(materials,'<u2'),'skin':[]}
                additions.append(part);records.append(part);geometries.append((*extra,mesh.textures))
            if group=='DF_MP7A1' and mesh is body:
                # The two controls and trigger pivot have deliberately dark
                # UV islands. Preserve them even when finish flags a shadow.
                authored_ids=[745,806,847,848,898]
                for ids in components(mesh):
                    if ids[0] in (22,616):
                        authored_ids.extend(ids)
                authored_mp7={tuple(sorted(mesh.indices[i])):i for i in authored_ids}
            seen=set()
            for geom_index,(points,faces,uv,materials,texture_paths) in enumerate(geometries):
                row=records[len(records)-len(geometries)+geom_index]
                points,faces,uv,materials=finish((points,faces,uv,materials),texture_paths,root,group,row['name'],seen,stats,geom_index>0)
                if group=='DF_MP7A1' and mesh is body:
                    # Share a continuous atlas strip from the sloped roof
                    # down to the slots, including the long rear triangle.
                    patch={982:(108,333),980:(510,333),744:(95,349),777:(479,349)}
                    if geom_index==0:
                        for v in (980,982):
                            uv[faces==v]=np.array(patch[v])/512
                    elif geom_index==1 or row['name'].endswith('(right receiver step)'):
                        for i in np.flatnonzero(np.isin(faces,list(patch)).all(1)):
                            uv[i]=np.array([patch[v] for v in faces[i]])/512
                            materials[i]=0
                    # Use narrow strips of the same brushed metal for the
                    # end-on steps. Adjacent triangles share the seam UVs.
                    shoulder=None
                    if row['name'].endswith('(left shoulder)'):
                        shoulder={731:(221,287),767:(235,287),740:(235,292),
                                  728:(222,295),722:(222,329),769:(222,331),
                                  724:(222,345),744:(235,343)}
                    elif row['name'].endswith('(right receiver step)'):
                        shoulder={731:(221,282),983:(235,287),734:(222,295),
                                  733:(222,331),982:(235,331),744:(235,343),724:(222,345)}
                    if shoulder:
                        for i,tri in enumerate(faces):
                            if all(v in shoulder for v in tri):
                                uv[i]=np.array([shoulder[v] for v in tri])/512
                                materials[i]=0
                    # Mirrored triangles reverse the source corner order.
                    # The trigger return also uses a local vertex numbering.
                    trigger_return=row['name'].endswith('(trigger return)')
                    if geom_index in (0,1) or trigger_return:
                        for i,face in enumerate(faces):
                            source=face.astype(int)
                            if trigger_return:
                                if np.any(source<8):continue
                                source+=800
                            donor=authored_mp7.get(tuple(sorted(source)))
                            if donor is None:continue
                            order=np.argmax(source[:,None]==mesh.indices[donor],axis=1)
                            uv[i]=mesh.uv[donor,order]
                            materials[i]=mesh.material[donor]
                if group=='DD_G36C' and mesh is body and geom_index==0:
                    assert np.array_equal(faces,mesh.indices)
                    uv[g36_stock_faces]=g36_stock_uv[g36_stock_faces]
                    materials[g36_stock_faces]=len(texture_paths)
                    texture_paths=[*texture_paths,g36_stock_path]
                    # The stock roof has usable detail in the original atlas.
                    stock=next(ids for ids in components(mesh) if ids[0]==900)
                    tri=mesh.xyz[mesh.indices[stock]]@frame('g36c')
                    normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
                    roof=stock[(np.abs(normal).argmax(1)==1)&(normal[:,1]>0)]
                    forward=roof[(mesh.xyz[mesh.indices[roof]]@frame('g36c'))[:,:,0].min(1)>97.5]
                    authored=mesh.uv[forward]
                    forward=forward[abs(np.linalg.det(authored[:,1:]-authored[:,:1]))>1e-8]
                    uv[forward]=mesh.uv[forward]
                    materials[forward]=mesh.material[forward]
                    # Continue the authored strip towards the pad. Compress its
                    # horizontal span into the same atlas island to avoid wrap.
                    rear=np.intersect1d(roof,[982,983])
                    localized=mesh.xyz[mesh.indices[rear]]@frame('g36c')
                    uv[rear]=mesh.uv[rear]
                    uv[rear,:,0]=(228.4+(97.6-localized[:,:,0])*.78)/256
                    materials[rear]=mesh.material[rear]
                if group=='DC_FAMAS' and mesh is body and geom_index==0:
                    # Keep aperture, handle and screws on their source atlas.
                    local=points[faces]@frame('famas_body')
                    sight=(local[:,:,1].max(1)>-8)&(local[:,:,0].min(1)>102)
                    assert np.array_equal(faces,mesh.indices)
                    src=mesh.uv.astype(float)
                    sight&=abs(np.linalg.det(src[:,1:]-src[:,:1]))>1e-10
                    uv[sight]=mesh.uv[sight]
                    # Preserve the continuous side artwork on the rear stock.
                    # Dark print along the lower edge is part of the atlas.
                    receiver=next(i for i in components(mesh) if i[0]==631)
                    tri=local[receiver]
                    normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
                    stock=receiver[(tri[:,:,0].max(1)<102)&(np.abs(normal).argmax(1)==2)]
                    stock=stock[abs(np.linalg.det(src[stock,1:]-src[stock,:1]))>1e-10]
                    uv[stock]=src[stock]
                    materials[stock]=mesh.material[stock]
                    # Preserve the continuous art across those triangles.
                    # Use the lifted atlas only on the stock's lower edge.
                    lower=stock[(local[stock,:,1].max(1)<-20)&(materials[stock]==1)]
                    materials[lower]=len(texture_paths)
                    texture_paths=[*texture_paths,famas_stock_path]
                    # Inset both sides into the curved grip island. Keep its
                    # molded shading but avoid the black finger-groove padding.
                    grip=next(i for i in components(mesh) if i[0]==4)
                    side=grip[np.ptp(local[grip,:,2],axis=1)<.9]
                    u,v=(256*src[side]).transpose(2,0,1)
                    v=25+(v-18)*.85
                    mid=np.interp(v,[25,36,45,57,71,85,95],[42,43,47,51,55,57,56])
                    uv[side]=np.stack([mid+6*np.tanh((u-mid)/10),v],axis=2)/256
                    materials[side]=0
                if group=='DC_FAMAS' and mesh.name.lower()=='famas_mag' and geom_index==0:
                    local=points[faces]@frame('famas_body')
                    cross=np.cross(local[:,1]-local[:,0],local[:,2]-local[:,0])
                    back=(abs(cross).argmax(1)==0)&(local[:,:,0].mean(1)<93)
                    if back.any():
                        uv[back]=project(points[faces[back]],root/mesh.textures[1],32)
                        materials[back]=1
                texture_paths=[aw_path if path.lower().endswith('/awm_3.dds') else path for path in texture_paths]
                if (group=='DC_FAMAS' and mesh.name.lower()=='famas_mag') or 'detachable magazine' in row['name']:
                    row['reloadSlide']=reload_slide(archive,group)
                row.update(textures=texture_paths,idx=encode(faces,'<u2'),uv=encode(uv,'<f4'),material=encode(materials,'<u2'))
                obj.append('o '+re.sub(r'[^A-Za-z0-9_.-]','_',mesh.name))
                obj.extend('v %.7f %.7f %.7f'%tuple(v) for v in points)
                for i,path in enumerate(texture_paths):
                    label=re.sub(r'[^A-Za-z0-9_.-]','_',mesh.name)+'_'+str(geom_index)+'_'+str(i)
                    mtl.extend(['newmtl '+label,'Kd 1 1 1','map_Kd '+os.path.relpath(root/path,folder).replace('\\','/'),''])
                last=None
                for i,(face,coords) in enumerate(zip(faces,uv)):
                    obj.extend('vt %.7f %.7f'%tuple(v) for v in coords)
                    material=int(materials[i]);label=re.sub(r'[^A-Za-z0-9_.-]','_',mesh.name)+'_'+str(geom_index)+'_'+str(material%len(texture_paths)) if texture_paths else None
                    if label!=last and label:obj.append('usemtl '+label);last=label
                    obj.append('f '+' '.join(str(int(v)+1+vertex_offset)+'/'+str(uv_offset+3*i+j+1) for j,v in enumerate(face)))
                vertex_offset+=len(points);uv_offset+=3*len(faces)
        (folder/'model.obj').write_text('\n'.join(obj)+'\n',encoding='utf8')
        (folder/'materials.mtl').write_text('\n'.join(mtl),encoding='utf8')
        (folder/'mesh.json').write_text(json.dumps({'source':'Animation/1st_motion01.chf','controller':'Data/firstperson_controller.xml','parts':records},separators=(',',':')),encoding='utf8')
        if args.preview_dir:
            path=args.preview_dir/('weapon-repair-'+group+'.js');key='preview/'+path.name
            path.write_text('receiveAsset('+json.dumps(key)+','+json.dumps(records,separators=(',',':'))+');',encoding='utf8')
        summary[group]={'shell':body.name,'axis':np.round(axis,5).tolist(),'plane':center,'original_faces':len(body.indices),'added_faces':sum(len(base64.b64decode(p['idx']))//6 for p in additions),'rear_cap_faces':sum(len(base64.b64decode(p['idx']))//6 for p in additions if '(rear cap)' in p['name']),'removed_faces':sum(len(p.get('removedFaces',[])) for p in additions),'strategy':('complete third-person box fitted to first-person rig' if group=='DV_MEDIC_BOX' else 'original shell with local UV and geometry repairs' if group=='DD_G36C' else 'original preserved' if group in ('DJ_PZF_3','DJ_RPG_7') else 'targeted reconstruction')}
        summary[group]['checks']=dict(stats)
        print(group,body.name,'reconstructed faces',summary[group]['added_faces'],flush=True)
    audit(out,groups)
    from weapon_media import build_media
    media=build_media(root,out,args.preview_dir,WEAPONS)
    if args.preview_dir:
        digest=hashlib.sha256()
        digest.update(padded.read_bytes())
        digest.update((root/famas_stock_path).read_bytes())
        digest.update(g36_stock_file.read_bytes())
        for group in summary:
            digest.update((args.preview_dir/('weapon-repair-'+group+'.js')).read_bytes())
        code='window.weaponRepairs='+json.dumps([group for group,info in summary.items() if info.get('added_faces',0) or info.get('checks',{}).get('uv_remapped')])+';window.weaponRepairsVersion='+json.dumps(digest.hexdigest()[:16])+';'
        code+='window.weaponTextureBundles='+json.dumps({
            aw_path.lower():'preview/weapon-repair-awm-texture.js',
            famas_stock_path.lower():'preview/weapon-repair-famas-stock-texture.js',
            g36_stock_path.lower():'preview/weapon-repair-g36c-stock-texture.js'})+';'
        (args.preview_dir/'weapon-repair-index.js').write_text(code+media,encoding='utf8')
    (out/'repair-report.json').write_text(json.dumps(summary,indent=2),encoding='utf8')
    print('Saved reconstructed weapon data to',out,flush=True)
if __name__=='__main__':main()
