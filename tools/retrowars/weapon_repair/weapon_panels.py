"""Local coordinates and closure profiles for the first-person archive."""
import numpy as np

def frame(name):
    if name=='g36c':
        z=np.array([-.18225,-.11652,.97632]);x=np.cross([0,1,0],z);x/=np.linalg.norm(x)
        return np.array([x,np.cross(z,x),z]).T
    if name=='p90_body':
        z,y=[-.3401,.0425,.9394],[-.0881,.9931,-.0768]
    elif name in ('mp7_1st_body','tmp9'):
        z,y=[-.1998,-.0039,.9798],[.0886,.9958,.0221]
    else:
        z,y=[-.236,-.2042,.9501],[-.0208,.9785,.2051]
    return np.array([np.cross(y,z),y,z]).T

def components(mesh):
    _,ids=np.unique(mesh.xyz.round(3),axis=0,return_inverse=True)
    buckets={}
    for i,face in enumerate(ids[mesh.indices]):
        for v in face:buckets.setdefault(v,[]).append(i)
    seen=set()
    for i in range(len(mesh.indices)):
        if i in seen:continue
        todo=[i];group=[]
        while todo:
            j=todo.pop()
            if j in seen:continue
            seen.add(j);group.append(j)
            for v in ids[mesh.indices[j]]:todo.extend(buckets.pop(v,[]))
        yield np.array(group)

def sides(mesh):
    # Split connected shells on their own center planes. Interpolate UVs at
    # the cut, so crosswise faces meet exactly instead of overlapping.
    tar=mesh.name.lower()=='tar21_body'
    B=frame(mesh.name.lower());inv=np.linalg.inv(B)
    local=mesh.xyz@B
    removed=[];tris=[];uv=[];mat=[]
    for ids in components(mesh):
        points=local[mesh.indices[ids]]
        x,y,z=points.min((0,1));X,Y,Z=points.max((0,1))
        if tar:
            if z<-34 and Z<-34 and x>70 and X<160 and y<-8 and X-x<6:
                # Restore the matching screw heads over the mirrored recesses.
                for i in ids:
                    q=local[mesh.indices[i]].copy()
                    q[:,2]=-66.66-q[:,2]
                    tris.append(q[::-1]);uv.append(mesh.uv[i,::-1]);mat.append(mesh.material[i])
                continue
            if y<-40 or X<65 or Y>-5 or X<70 or x>160:continue
            if X-x<22 and y>-24:continue
            center=-33.575 if y<-30 else -33.33
        else:
            # The muzzle has a partial circumference and the upper receiver
            # has an unfinished right wall. Keep the left UVs on both halves.
            if ids[0] in (0,1354,1377):
                removed.extend(ids.tolist());continue
            if (y>-3.5 and ids[0] not in (0,276)) or X<108:continue
            if x>133 and Z>-28 and y<-16:
                removed.extend(ids.tolist());continue
            if X-x<8 and y>-15 and ids[0]!=0:continue
            center=-32.25 if ids[0]==0 else -32.845 if y<-15 else -32.65
        removed.extend(ids.tolist())
        edges={}
        def emit(p,t,m):
            tris.append(p);uv.append(t);mat.append(m)
            other=p.copy();other[:,2]=2*center-other[:,2]
            tris.append(other[::-1]);uv.append(t[::-1]);mat.append(m)
        for i in ids:
            poly=[]
            corners=np.column_stack((local[mesh.indices[i]],mesh.uv[i]))
            for a,b in zip(corners,np.roll(corners,-1,axis=0)):
                if a[2]<=center:poly.append(a)
                if (a[2]<center<b[2]) or (b[2]<center<a[2]):
                    poly.append(a+(b-a)*((center-a[2])/(b[2]-a[2])))
            if len(poly)<3:continue
            poly=np.array(poly)
            for j in range(1,len(poly)-1):
                q=poly[[0,j,j+1]]
                emit(q[:,:3],q[:,3:],mesh.material[i])
            for a,b in zip(poly,np.roll(poly,-1,axis=0)):
                key=tuple(sorted((tuple(a[:3].round(3)),tuple(b[:3].round(3)))))
                edges.setdefault(key,[]).append((a,b,mesh.material[i]))
        if not tar and ids[0] in (0,135,276):continue
        for entries in edges.values():
            if len(entries)!=1:continue
            a,b,m=entries[0]
            if max(center-a[2],center-b[2])<.001:continue
            # Bridge open silhouette edges across the width of the grip/receiver.
            q=np.array([b,a,a,b]);q[2:,2]=2*center-q[2:,2]
            d=b[3:]-a[3:];offset=np.array([-d[1],d[0]])*.12
            q[2:,3:]+=offset
            for f in [[0,1,2],[0,2,3]]:
                t=q[f,:3]
                if np.linalg.norm(np.cross(t[1]-t[0],t[2]-t[0]))>1e-5:
                    tris.append(t)
                    # A strip perpendicular to the source face often runs into
                    # the atlas padding. Project these bridges onto clean fabric.
                    uv.append(np.zeros((3,2)) if tar and t[:,1].min()<-14 else q[f,3:])
                    mat.append(m)
    xyz=np.vstack(tris)@inv
    return (xyz.astype('f'),np.arange(len(xyz),dtype='u2').reshape(-1,3),np.array(uv),np.array(mat)),sorted(removed)

def xm8_sides(mesh):
    # The XM8's model is whole but for the grip, its foot, the butt, the
    # trigger and its guard, which have one side. Copy the faces without a
    # counterpart over the gun's own middle plane onto the rims they lack.
    n=np.array([-.7529484,-.6555753,-.0573566]);middle=-7.2328179
    n/=np.linalg.norm(n)
    xyz=mesh.xyz.astype(float);faces=mesh.indices
    corners=xyz[faces];centers=corners.mean(1)
    normals=np.cross(corners[:,1]-corners[:,0],corners[:,2]-corners[:,0])
    normals/=np.maximum(np.linalg.norm(normals,axis=1),1e-9)[:,None]
    over=lambda v:v-2*np.outer(v@n-middle,n)
    donors=[]
    for ids in components(mesh):
        if ids[0] not in (775,806,851,855,931):continue
        for i in ids:
            near=np.linalg.norm(centers[ids]-over(centers[i:i+1]),axis=1)<1.2
            facing=normals[ids]@(normals[i]-2*(normals[i]@n)*n)>.9
            if not (near&facing).any():donors.append(i)
    points=over(xyz)
    for ids in components(mesh):
        pool=np.unique(faces[ids])
        for v in pool:
            d=np.linalg.norm(xyz[pool]-points[v],axis=1)
            # the grip's rims have one corner there where this side has two
            if d.min()<(.9 if ids[0]==851 else .35):points[v]=xyz[pool[d.argmin()]]
    donors=np.array(donors);t=points[faces[donors]]
    donors=donors[np.linalg.norm(np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]),axis=1)>1e-4]
    return points.astype('f'),faces[donors][:,::-1],mesh.uv[donors][:,::-1],mesh.material[donors]

def panels(mesh):
    name=mesh.name.lower();B=frame(name);inv=np.linalg.inv(B)
    local=mesh.xyz@B
    def panel(label,points,faces=None,coords=None,material=0):
        p=np.array(points)
        if faces is None:faces=[(0,j,j+1) for j in range(1,len(p)-1)]
        f=np.array(faces,dtype='u2')
        if coords is None:coords=np.zeros((len(f),3,2))
        return label,((p@inv).astype('f'),f,coords,np.full(len(f),material,'u2'))
    def band(label,path,left,right):
        pts=[(x,y,z) for x,y in path for z in [left,right]]
        return panel(label,pts,[(i,i+1,i+2) if i%2==0 else (i+1,i,i+2) for i in range(len(pts)-2)])
    def strips(label,rows):
        # Ordered cross sections keep the bevels, without a diagonal fan
        # cutting through the muzzle or projecting past the side walls.
        pts=[(x,y,z) for x,y,l,r in rows for z in (l,r)]
        return panel(label,pts,[(i,i+1,i+2) if i%2==0 else (i+1,i,i+2) for i in range(len(pts)-2)])
    if name=='g36c':
        yield strips('handguard front',[(179.46,-3.25,-29.57,-26.14),(179.58,-3.57,-29.78,-25.9),(180.52,-6.01,-30.05,-25.49),(181.82,-10.02,-30.36,-24.89),(181.87,-10.55,-30.31,-25.1),(181.96,-12.69,-28.39,-26.72)])
    if name=='mp7_1st_body':
        # The source has one side profile and only some of the edge
        # strips. Copy that outline across the existing width, then join
        # only exposed rim segments. The opening stays between the parts.
        def profile(label,start,end,left,right,rim):
            ids=np.arange(start,end+1)
            donor=np.isin(mesh.indices,ids).all(1)
            faces=mesh.indices[donor].astype(int)-start
            n=len(ids)
            points=local[ids]
            opposite=points+local[right]-local[left]
            # Snap to the authored seams where the strips already exist.
            for row in opposite:
                d=np.linalg.norm(local-row,axis=1)
                if d.min()<.001:row[:]=local[d.argmin()]
            tris=list(faces[:,::-1]+n)
            for a,b in rim:
                a-=start;b-=start
                if any((a,b) in zip(t,np.roll(t,-1)) for t in faces):
                    a,b=b,a
                tris.extend([(a,b,b+n),(a,b+n,a+n)])
            # Preserve authored shading on the opposite side. Only the
            # narrow thickness strips need new atlas coordinates.
            _,(xyz,f,uv,mats)=panel(label,np.vstack([points,opposite]),tris)
            uv[:len(faces)]=mesh.uv[donor,::-1]
            mats[:len(faces)]=mesh.material[donor]
            return label,(xyz,f,uv,mats)
        yield profile('guard return',989,1000,402,18,
                      [(990,989),(989,1000),(993,992),(994,993),(995,994),(996,995)])
        yield profile('trigger return',808,815,410,26,
                      [(808,809),(809,810),(810,811),(815,808),(814,815)])
        yield band('front grip spine',[(121.4,-6.10),(121.4,-18.39),(121.87,-19.18)],-33.36,-31.74)
        # Bridge the short break between the left receiver bevel and floor.
        # The patch ends at the floor edge, outside the trigger guard.
        yield panel('left underside bevel',[
            (127.416,-4.449,-34.479),(130.041,-4.028,-34.468),
            (130.041,-4.981,-34.002),(127.416,-4.981,-34.060)
        ],[(0,1,2),(0,2,3)])
        # Each sight has one bent opening. Stitch its two planes to the
        # actual source corners, including the long wall below the bevel.
        def stitch(label,ids):
            f=np.array([[ids[0],b,c] for b,c in zip(ids[1:],ids[2:])],'u2')
            return label,(mesh.xyz,f,None,np.zeros(len(f),'u2'))
        for end,wall,label in [([56,47,52,60,51,63],[55,63,51,50],'front'),
                               ([302,300,296,297,295,292],[293,292,295,294],'rear')]:
            yield stitch(label+' sight face',end)
            yield stitch(label+' sight right wall',wall)
        yield stitch('rear sight dial',[66,67,130,69,132,71,73,75,77,134,79,129])
        yield band('front post',[(138.55,4.93),(138.55,5.72)],-32.72,-32.38)
        yield strips('receiver front',[(144.94,2.43,-32.82,-32.05),(145.03,2.11,-33.29,-31.58),(145.68,-.16,-34.34,-30.59),(146.51,-4.02,-34.28,-30.78),(146.73,-4.92,-33.50,-30.90),(146.15,-6.59,-33.33,-31.54)])
        yield strips('rail bevel',[(142.15,3.39,-33.32,-31.57),(142.25,3.29,-33.40,-31.48),(144.06,1.61,-33.45,-31.47)])
        yield panel('receiver cheek',[(145.68,-.18,-30.59),(146.51,-4.02,-30.78),(146.73,-4.92,-30.90),(145.75,-4.93,-30.90)])
        yield panel('chin bevel',[(145.75,-4.93,-30.9),(146.73,-4.92,-30.90),(146.15,-6.59,-31.54)])
    if name=='p90_body':
        # Rear and lower faces share a bent rim. Complete the missing bevels
        # using the corresponding cross-section from the other end.
        section=[(-23.4,-53.6),(-23.9,-54.26),(-28.97,-54.26),(-30.71,-53.61),(-31.56,-52.6),(-31.56,-50.57),(-30.71,-49.57),(-28.97,-48.91),(-23.9,-48.91),(-23.4,-49.59)]
        yield panel('lower butt plate',[(71,y,z) for y,z in section])
        for i in (4,5,6):
            yield panel('stock bevel '+str(i),[(x,*section[j]) for x,j in [(71,i),(89.06,i),(89.06,i+1),(71,i+1)]])
        yield band('nose',[(133.77,-19.37),(133.04,-19.37),(133.04,-22.50),(133.62,-22.49)],-53.21,-49.97)
        yield band('lower nose',[(133.62,-22.49),(133.62,-25.53),(133.30,-29.64)],-53.58,-49.59)
        yield band('sight front',[(132.92,-9.08),(133.51,-12.55),(133.77,-19.37)],-53.21,-49.97)
        yield band('lower receiver',[(107.2,-23.4),(114.9,-23.4),(114.9,-22.5),(133.62,-22.5)],-53.58,-49.59)
    if name=='tmp9':
        yield strips('receiver front',[(140.79,2.49,-34.34,-30.96),(140.90,2.15,-35.12,-30.17),(140.98,1.96,-35.35,-29.93),(141.26,1.23,-35.8,-29.49),(141.71,.02,-35.8,-29.49),(142.16,-1.19,-35.8,-29.49),(143.06,-3.38,-35.8,-29.49),(143.13,-3.65,-35.65,-29.65),(143.13,-4.47,-34.57,-30.73)])
        yield band('rail front',[(140.27,3.75),(140.84,2.25)],-34.36,-30.97)
        half=[(1.09,-32.25),(1.09,-33.44),(.28,-34.34),(-.97,-34.64),(-2.22,-34.27),(-3.04,-33.44),(-3.04,-32.25)]
        rim=half+[(y,-64.5-z) for y,z in half[-2:0:-1]]
        # A round silhouette with a small shoulder at the existing collar.
        center=np.array([-.975,-32.25])
        circle=np.arange(24)*np.pi/12
        unit=np.stack([np.cos(circle),-np.sin(circle)],axis=1)
        def cross_section(x,radius):
            return [(x,y,z) for y,z in center+unit*radius]
        def ring(label,a,b):
            count=len(a)
            faces=[f for i in range(count) for j in [(i+1)%count]
                   for f in [(i,j,i+count),(j,j+count,i+count)]]
            return panel(label,a+b,faces)
        shoulder=cross_section(143.04,1.42)
        tube=cross_section(143.62,1.14)
        edge=cross_section(147.23,1.14)
        lip=cross_section(147.23,.57)
        recess=cross_section(146.65,.57)
        yield ring('barrel shoulder',shoulder,tube)
        yield ring('barrel tube',tube,edge)
        yield ring('muzzle lip',edge,lip)
        yield ring('muzzle recess',lip,recess)
        yield panel('muzzle recess backing',recess)
        outer=[(143.04,y,z) for y,z in rim]
        transition=[]
        for i in range(12):
            j=(i+1)%12
            a,b,c=12+2*i,12+2*i+1,12+2*j
            transition.extend([(i,j,b),(i,b,a),(j,c,b)])
        yield panel('collar front',outer+shoulder,transition)
        yield panel('barrel collar',[(x,y,z) for x in (140.9,143.04) for y,z in rim],[(a,b,c) for i in range(12) for j in [(i+1)%12] for a,b,c in [(i,j,i+12),(j,j+12,i+12)]])
    if name=='tar21_body':
        yield panel('optic housing front',[(130.3,-.2,-30.6),(130.3,-.2,-36.2),(130.4,-4.1,-36.2),(130.1,-4.3,-36.1),(130.,-4.3,-30.4)])
        yield band('optic foot',[(130.1,-4),(130.2,-5.7),(128,-5.7)],-35.8,-31.)
        yield band('handguard front seam',[(131.,-5.3),(132.6,-9.9)],-35.9,-30.6)
        yield band('butt base',[(60.41,-31.15),(63.25,-31.07)],-36.77,-29.82)
    if name=='famas_body':
        yield band('carry handle rear foot',[(104.84,-9.41),(108.82,-9.23)],-33.35,-31.15)
        yield band('carry handle front foot',[(153.68,-6.92),(156.36,-6.8)],-33.35,-31.15)


def paired_shell(mesh, first_face, axis, offset):
    # Rebuild just the selected connected shell from the textured half.
    # Cut through crossing triangles before reflecting to keep the seam shared.
    ids=next(ids for ids in components(mesh) if ids[0]==first_face)
    axis=np.asarray(axis,dtype=float)
    verts=[];uv=[];mat=[]
    for i in ids:
        corners=np.column_stack((mesh.xyz[mesh.indices[i]],mesh.uv[i])).astype(float)
        poly=[]
        for a,b in zip(corners,np.roll(corners,-1,axis=0)):
            da=a[:3]@axis-offset;db=b[:3]@axis-offset
            if da<=0:poly.append(a)
            if da*db<0:poly.append(a+(b-a)*da/(da-db))
        for j in range(1,len(poly)-1):
            t=np.array([poly[0],poly[j],poly[j+1]])
            q=t[:,:3]
            other=q-2*np.outer(q@axis-offset,axis)/(axis@axis)
            verts.extend([q,other[::-1]])
            uv.extend([t[:,3:],t[::-1,3:]])
            mat.extend([mesh.material[i]]*2)
    xyz=np.vstack(verts).astype('f')
    return ids,(xyz,np.arange(len(xyz),dtype='u2').reshape(-1,3),np.array(uv),np.array(mat,'u2'))
