import bpy,sys,math,numpy as np,random,json
sys.path.insert(0,'/tmp/work/scripts')
import human as H, mh
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

def build_body(name,P):
    V,VT,F,FT,G=H.build_V(P)
    ob,used,remap=H.make_mesh(name,V,VT,F,FT,G)
    # landmark joints before posing (head is not posed)
    sk,J=mh.joints(V)
    Jb={k:Vector(H.to_bl(v)) for k,v in J.items()}
    # bone weights we want as attributes (face regions)
    w=json.load(open(mh.MH+'/rigs/default_weights.mhw'))['weights']
    n=len(used)
    def wsum(prefixes):
        a=np.zeros(n)
        for bn,lst in w.items():
            if any(bn.startswith(p) for p in prefixes):
                for vi,wt in lst:
                    if vi in remap: a[remap[vi]]+=wt
        return np.clip(a,0,1)
    regions={'lip':wsum(['oris']),'lid':wsum(['orbicularis']),'cheek':wsum(['risorius','levator']),
             'jaw':wsum(['jaw']),'headw':wsum(['head','jaw','oris','orbicularis','risorius','levator','temporalis','oculi','special0','tongue','eye']),
             'hand':wsum(['wrist','finger','metacarpal']),'foot':wsum(['foot','toe']),'neck':wsum(['neck']),
             'uleg':wsum(['upperleg']),'lleg':wsum(['lowerleg']),'uarm':wsum(['upperarm','shoulder']),'larm':wsum(['lowerarm']),
             'torso':wsum(['spine','pelvis','root','breast','clavicle','special0'])}
    ao,_=H.rig(name,V,used,remap,ob)
    H.pose_relaxed(ao,**P.get('pose',{}))
    bpy.context.view_layer.update()
    PB={pb.name:(ao.matrix_world@pb.head,ao.matrix_world@pb.tail) for pb in ao.pose.bones}
    H.apply_arm(ob)
    bpy.data.objects.remove(ao)
    co=np.array([v.co for v in ob.data.vertices]); zmin=co[:,2].min()
    me=ob.data
    me.transform(Matrix.Translation((0,0,-zmin)))
    for k in Jb: Jb[k]=Jb[k]+Vector((0,0,-zmin))
    for k in PB: Jb['P:'+k]=(PB[k][0]+Vector((0,0,-zmin)),PB[k][1]+Vector((0,0,-zmin)))
    for k,a in regions.items():
        at=me.attributes.new(k,'FLOAT','POINT'); at.data.foreach_set('value',a.astype(np.float32))
    # keep vertex groups? remove to save memory
    ob.vertex_groups.clear()
    return ob,Jb,regions,(V,VT,F,FT,G,used,remap,zmin)

def head_frame(Jb):
    eL=Jb['eye.L____head']; eR=Jb['eye.R____head']
    em=(eL+eR)/2
    return eL,eR,em

def sample_surface(ob,mask_fn,count,seed=1):
    """area weighted random points on faces of ob where mask_fn(points)->bool"""
    me=ob.data; me.calc_loop_triangles()
    tri=np.zeros(len(me.loop_triangles)*3,dtype=np.int32); me.loop_triangles.foreach_get('vertices',tri); tri=tri.reshape(-1,3)
    co=np.zeros(len(me.vertices)*3); me.vertices.foreach_get('co',co); co=co.reshape(-1,3)
    A,B,C=co[tri[:,0]],co[tri[:,1]],co[tri[:,2]]
    cen=(A+B+C)/3; keep=mask_fn(cen)
    A,B,C=A[keep],B[keep],C[keep]
    area=np.linalg.norm(np.cross(B-A,C-A),axis=1)/2
    rng=np.random.default_rng(seed)
    idx=rng.choice(len(area),count,p=area/area.sum())
    r1=np.sqrt(rng.random(count)); r2=rng.random(count)
    P=(1-r1)[:,None]*A[idx]+(r1*(1-r2))[:,None]*B[idx]+(r1*r2)[:,None]*C[idx]
    N=np.cross(B[idx]-A[idx],C[idx]-A[idx]); N/=np.linalg.norm(N,axis=1)[:,None]
    return P,N

def make_curves(name,strands,radius_root,radius_tip,mat):
    """strands: list of (k,3) arrays"""
    cu=bpy.data.hair_curves.new(name)
    sizes=[len(s) for s in strands]
    cu.add_curves(sizes)
    pos=np.concatenate(strands).astype(np.float32)
    cu.position_data.foreach_set('vector',pos.ravel())
    rad=np.concatenate([np.linspace(radius_root,radius_tip,len(s)) for s in strands]).astype(np.float32)
    at=cu.attributes.get('radius') or cu.attributes.new('radius','FLOAT','POINT')
    at.data.foreach_set('value',rad)
    cu.materials.append(mat)
    ob=bpy.data.objects.new(name,cu); bpy.context.collection.objects.link(ob)
    return ob

def bvh_of(ob):
    me=ob.data
    co=[v.co.copy() for v in me.vertices]
    polys=[tuple(p.vertices) for p in me.polygons]
    return BVHTree.FromPolygons(co,polys)

def eyes(ob_body,data,Jb,iris_col,name):
    V,VT,F,FT,G,used,remap,zmin=data
    E=mh.fit_proxy(V,mh.MH+'/eyes/high-poly/high-poly.mhclo')
    Eb=H.to_bl(E)+np.array([0,0,-zmin])
    import mats as M
    out=[]
    for side,sel in (('L',Eb[:,0]>0),('R',Eb[:,0]<0)):
        P=Eb[sel]; c=(P.max(0)+P.min(0))/2; r=float((P.max(0)-P.min(0)).max()/2)*0.84
        bpy.ops.mesh.primitive_uv_sphere_add(segments=64,ring_count=48,radius=r,location=(c+np.array([0,r*0.12,0])).tolist())
        e=bpy.context.active_object; e.name=f'{name}_eye{side}'
        e.rotation_euler=(math.radians(90),0,0)  # local +Z -> world -Y
        bpy.ops.object.shade_smooth()
        e.data.materials.append(eye_mat(iris_col,r,name+side))
        out.append(e)
    return out

def eye_mat(iris_col,r,name):
    import mats as M
    m,nt,p=M.new('eye_'+name); L=nt.links
    tc=M._n(nt,'ShaderNodeTexCoord'); sep=M._n(nt,'ShaderNodeSeparateXYZ'); L.new(tc.outputs['Object'],sep.inputs[0])
    z=M.mathn(nt,'DIVIDE',sep.outputs['Z'],r)
    ang=M.mathn(nt,'ARCCOSINE',M.mathn(nt,'MINIMUM',z,1.0))
    deg=M.mathn(nt,'MULTIPLY',ang,57.2958)
    # streaky iris
    ns=M._n(nt,'ShaderNodeTexNoise'); ns.inputs['Scale'].default_value=60; ns.inputs['Detail'].default_value=8
    L.new(tc.outputs['Object'],ns.inputs['Vector'])
    ic=M.mix(nt,ns.outputs['Fac'],tuple(x*0.5 for x in iris_col[:3])+(1,),tuple(min(1,x*1.6) for x in iris_col[:3])+(1,))
    # darker limbal ring
    limb=M._n(nt,'ShaderNodeMapRange'); L.new(deg,limb.inputs['Value']); limb.inputs[1].default_value=30; limb.inputs[2].default_value=36
    ic=M.mix(nt,limb.outputs[0],ic,(0.02,0.02,0.02,1))
    pup=M.mathn(nt,'LESS_THAN',deg,11.5)
    ic=M.mix(nt,pup,ic,(0.005,0.005,0.005,1))
    iris=M.mathn(nt,'LESS_THAN',deg,37)
    sclera=M.mix(nt,M.mathn(nt,'MULTIPLY',M.mathn(nt,'GREATER_THAN',deg,70),0.4),(0.8,0.76,0.72,1),(0.75,0.6,0.58,1))
    col=M.mix(nt,iris,sclera,ic)
    L.new(col,p.inputs['Base Color'])
    p.inputs['Roughness'].default_value=0.35; p.inputs['Coat Weight'].default_value=1.0; p.inputs['Coat Roughness'].default_value=0.02
    p.inputs['Subsurface Weight'].default_value=0.1
    return m

def head_basis(Jb):
    eL,eR,em=head_frame(Jb)
    # skull center: behind eye midpoint
    C=em+Vector((0,0.085,0.03))
    return C,em

def scalp_mask_fn(Jb,front_e=0.0,style='male'):
    C,em=head_basis(Jb)
    C=np.array(C)
    def f(P):
        d=P-C; r=np.linalg.norm(d,axis=1)
        az=np.degrees(np.arctan2(d[:,0],-d[:,1]))   # 0 front, +90 char left
        el=np.degrees(np.arcsin(np.clip(d[:,2]/np.maximum(r,1e-6),-1,1)))
        a=np.abs(az)
        # hairline elevation threshold by azimuth
        pts=np.array([[0,24+front_e],[20,22+front_e],[38,12],[55,2],[70,-1],[90,1],[110,-4],[130,-18],[150,-32],[180,-40]])
        th=np.interp(a,pts[:,0],pts[:,1])
        ok=(el>th)&(r<0.16)
        # ears: exclude lateral protrusions around side azimuth below ~25 deg elevation
        ear=(a>60)&(a<125)&(el<14)&(r>0.096)
        return ok&~ear
    return f

def _tan(d,n):
    d=d-n*d.dot(n)
    return d.normalized() if d.length>1e-8 else Vector((0,0,-1))

def grow(bvh,p0,n0,L,nseg,dir_fn,h_fn,rng,wav=0.0,free_after=None):
    p=Vector(p0); n=Vector(n0); pts=[p.copy()]
    d=_tan(dir_fn(p,0.0),n); step=L/nseg
    ph=rng.random()*6.28
    for i in range(1,nseg+1):
        t=i/nseg
        tgt=dir_fn(p,t)
        if free_after is not None and t>free_after:
            d=(d*0.5+tgt*0.5).normalized(); p=p+d*step
            q,nrm,_,dist=bvh.find_nearest(p)
            if q is not None and (p-q).dot(nrm)<0.004: p=q+nrm*0.004
        else:
            d=(d*0.55+_tan(tgt,n)*0.45).normalized()
            p=p+d*step
            q,nrm,_,dist=bvh.find_nearest(p)
            if q is not None:
                n=nrm; p=q+nrm*h_fn(t); d=_tan(d,n)
        if wav: p=p+Vector((math.sin(t*9+ph),math.cos(t*7+ph),0))*wav*t
        pts.append(p.copy())
    return np.array(pts)

def groom_short(ob,Jb,count,len_top,len_side,lift_front,part_x=0.02,front_e=0.0,seed=3,lift_top=0.006,messy=0.15):
    C,em=head_basis(Jb); Cn=np.array(C)
    bvh=bvh_of(ob); rng=np.random.default_rng(seed)
    P,N=sample_surface(ob,scalp_mask_fn(Jb,front_e),count,seed)
    out=[]
    for p,nn in zip(P,N):
        d=p-Cn; r=np.linalg.norm(d); el=math.degrees(math.asin(d[2]/r)); az=math.degrees(math.atan2(d[0],-d[1]))
        top=np.clip((el-30)/20,0,1)            # 0 side,1 top
        front=np.clip((25-abs(az))/25,0,1)*np.clip((el-15)/30,0,1)*np.clip(( -d[1]+0.02)/0.06,0,1)
        L=(len_side+(len_top-len_side)*top)*(0.75+0.5*rng.random())*(1+0.25*front)
        side=1 if p[0]>part_x else -1
        def dir_fn(q,t,top=top,side=side,front=front):
            back=Vector((0,1,0)); down=Vector((0,0,-1)); out_=Vector((side,0,0))
            crown=min(1.0,max(0.0,(q.y-Cn[1]+0.03)/0.04))
            v=back*(0.6+0.4*top)*(1-0.5*crown)+down*(0.9*(1-top)+1.2*crown)+out_*0.25*top+Vector((0,0,0.5))*front*(1-t)
            v=v+Vector((rng.normal(),rng.normal(),rng.normal()))*messy
            return v.normalized()
        hmax=(0.002+lift_top*top+lift_front*front)*(1-0.85*float(np.clip((p[1]-Cn[1]+0.03)/0.04,0,1)))
        h_fn=lambda t,h=hmax: 0.0005+h*math.sin(min(1,t*1.6)*math.pi/2)*(1-0.4*t)
        out.append(grow(bvh,p,nn,L,8,dir_fn,h_fn,rng))
    return out

def eyebrows(ob,Jb,count=500,thick=0.004,lift=0.0,arch=0.004,seed=5,length=0.008):
    bvh=bvh_of(ob); rng=np.random.default_rng(seed); out=[]
    eL,eR,em=head_frame(Jb)
    for e,s in ((eL,1),(eR,-1)):
        for i in range(count):
            u=rng.random()                       # 0 inner -> 1 outer
            x=e.x+s*(-0.014+0.040*u)
            z=e.z+0.017+lift+arch*math.sin(min(1,u*1.3)*math.pi)-0.004*u*u
            th=thick*(1.0-0.55*u)
            z+=rng.normal()*th*0.45
            o=Vector((x,e.y-0.08,z))
            hit,nrm,_,_=bvh.ray_cast(o,Vector((0,1,0)),0.2)
            if hit is None: continue
            def dir_fn(q,t,u=u,s=s):
                v=Vector((s*(0.3+0.7*u),0,0.9*(1-u)-0.25*u))
                return (v+Vector((rng.normal()*0.2,0,rng.normal()*0.2))).normalized()
            out.append(grow(bvh,hit,nrm,length*(0.7+0.5*rng.random()),4,dir_fn,lambda t:0.0004+0.0008*t,rng))
    return out

def groom_ponytail(ob,Jb,n_scalp=40000,n_tail=60000,tail_len=0.36,part_x=-0.012,seed=7,n_frame=260,frame_len=0.15):
    C,em=head_basis(Jb); Cn=np.array(C)
    bvh=bvh_of(ob); rng=np.random.default_rng(seed)
    # tie point: back of head, slightly above occiput
    T=Vector((0,Cn[1]+0.085,Cn[2]+0.0))
    hit,nrm,_,_=bvh.ray_cast(T+Vector((0,0.15,0)),Vector((0,-1,0)),0.3)
    if hit: T=hit+nrm*0.012
    P,N=sample_surface(ob,scalp_mask_fn(Jb,-2),n_scalp,seed)
    out=[]
    for p,nn in zip(P,N):
        pv=Vector(p)
        dist=(T-pv).length
        L=dist*1.25
        side=1 if p[0]>part_x else -1
        frontness=float(np.clip((-(p[1]-Cn[1])-0.02)/0.06,0,1))
        def dir_fn(q,t,side=side):
            v=(T-q)
            if v.length<0.02: v=Vector((0,0.3,-1))
            v=v.normalized()+Vector((side*0.5,0,0))*(1-t)*frontness
            return v.normalized()
        h_fn=lambda t,f=frontness: 0.003+0.011*f*math.sin(min(1,t*2)*math.pi/2)*(1-t)+0.004*t*t
        st=grow(bvh,p,nn,L,12,dir_fn,h_fn,rng)
        out.append(st)
    # ponytail clumps
    guides=[]
    for g in range(160):
        a=rng.random()*6.283; r=0.016*math.sqrt(rng.random())
        o=T+Vector((math.cos(a)*r,0.006,math.sin(a)*r))
        ln=tail_len*(0.75+0.35*rng.random())
        pts=[o.copy()]; d=Vector((rng.normal()*0.1,0.75,-0.4)).normalized(); p=o.copy()
        k=16; ph=rng.random()*6.28
        for i in range(1,k+1):
            t=i/k
            tgt=Vector((0.06*math.sin(t*5+ph)*t,0.05*(1-t),-1)).normalized()
            d=(d*0.75+tgt*0.25).normalized(); p=p+d*(ln/k)
            q,nn2,_,_=bvh.find_nearest(p)
            if q is not None and (p-q).dot(nn2)<0.015: p=q+nn2*0.015
            pts.append(p.copy())
        guides.append(np.array(pts))
    for i in range(n_tail):
        g=guides[rng.integers(len(guides))]
        off=rng.normal(size=3)*0.0065
        taper=np.linspace(1,0.4,len(g))[:,None]
        out.append(g+off*taper*np.array([1,1,0.5]))
    # face-framing loose strands
    eL,eR,em2=head_frame(Jb)
    for i in range(n_frame):
        s=1 if i%2 else -1
        root=Vector((s*(0.045+0.01*rng.random()),em2.y+0.02+0.015*rng.random(),em2.z+0.06+0.012*rng.random()))
        hit,nrm,_,_=bvh.ray_cast(root+Vector((0,-0.1,0)),Vector((0,1,0)),0.3)
        if hit is None: continue
        hit=hit+nrm*0.002
        k=12; pts=[hit.copy()]; p=hit.copy(); ph=rng.random()*6
        for j in range(1,k+1):
            t=j/k
            p=p+Vector((s*0.02*(1-t)+0.012*math.sin(t*7+ph),-0.004*math.cos(t*5+ph),-1)).normalized()*(frame_len/k)
            q,nn2,_,_=bvh.find_nearest(p)
            if q is not None and (p-q).dot(nn2)<0.006: p=q+nn2*0.006
            pts.append(p.copy())
        out.append(np.array(pts))
    return out,T

def groom_beard(ob,Jb,count=12000,length=0.007,seed=9):
    C,em=head_basis(Jb); bvh=bvh_of(ob); rng=np.random.default_rng(seed)
    me=ob.data
    lip=np.zeros(len(me.vertices),dtype=np.float32); me.attributes['lip'].data.foreach_get('value',lip)
    co=np.array([v.co for v in me.vertices]); mc=co[lip>0.8].mean(0)
    def mask(Pc):
        dx=np.abs(Pc[:,0]); dz=Pc[:,2]-mc[2]; front=Pc[:,1]<mc[1]+0.075
        jaw=(dz<0.0)&(dz>-0.075)&(dx<0.065)&front
        must=(dz>0.006)&(dz<0.022)&(dx<0.03)&(Pc[:,1]<mc[1]+0.01)
        side=(dz<0.02)&(dz>-0.05)&(dx>0.04)&(dx<0.072)&front&(Pc[:,1]>mc[1]+0.0)
        notlip=~((dx<0.028)&(np.abs(dz)<0.009))
        neck=Pc[:,2]>mc[2]-0.075
        return (jaw|must|side)&notlip&neck
    P,N=sample_surface(ob,mask,count,seed)
    out=[]
    for p,nn in zip(P,N):
        def dir_fn(q,t): return (Vector((0,0,-1))+Vector(rng.normal(size=3))*0.4).normalized()
        out.append(grow(bvh,p,nn,length*(0.6+0.8*rng.random()),3,dir_fn,lambda t:0.001+0.002*t,rng))
    return out
