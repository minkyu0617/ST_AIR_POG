import bpy,bmesh,math,numpy as np,sys
sys.path.insert(0,'/tmp/work/scripts')
from mathutils import Vector,Matrix
from mathutils.bvhtree import BVHTree
import mats as M

def ss(e0,e1,x):
    t=np.clip((x-e0)/(e1-e0),0,1); return t*t*(3-2*t)

def get_attr(me,name):
    a=np.zeros(len(me.vertices),dtype=np.float32); me.attributes[name].data.foreach_get('value',a); return a
def set_attr(me,name,arr):
    at=me.attributes.get(name) or me.attributes.new(name,'FLOAT','POINT'); at.data.foreach_set('value',np.asarray(arr,dtype=np.float32))
def get_co(me):
    c=np.zeros(len(me.vertices)*3); me.vertices.foreach_get('co',c); return c.reshape(-1,3)
def get_no(me):
    n=np.zeros(len(me.vertices)*3); me.vertices.foreach_get('normal',n); return n.reshape(-1,3)

def dup_part(body,name,keep_fn,subdiv=2):
    me=body.data.copy(); ob=bpy.data.objects.new(name,me); bpy.context.collection.objects.link(ob)
    ob.modifiers.clear(); me.materials.clear()
    co=get_co(me); keep=keep_fn(me,co)
    bm=bmesh.new(); bm.from_mesh(me); bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm,geom=[v for v in bm.verts if not keep[v.index]],context='VERTS')
    bm.to_mesh(me); bm.free()
    if subdiv:
        m=ob.modifiers.new('s','SUBSURF'); m.levels=subdiv; m.render_levels=subdiv
        bpy.context.view_layer.objects.active=ob
        for o in bpy.context.selected_objects: o.select_set(False)
        ob.select_set(True); bpy.ops.object.modifier_apply(modifier='s')
    return ob

def seg_coords(co,A,B):
    A=np.array(A); B=np.array(B); u=B-A; L=np.linalg.norm(u); u/=L
    rel=co-A; t=rel@u/L; r=rel-np.outer(rel@u,u)
    rn=r/np.maximum(np.linalg.norm(r,axis=1),1e-6)[:,None]
    return t,rn,u

def polyline_dist(co,pts):
    pts=np.array(pts); d=np.full(len(co),1e9); tt=np.zeros(len(co))
    acc=0; segL=[np.linalg.norm(pts[i+1]-pts[i]) for i in range(len(pts)-1)]; tot=sum(segL)
    for i in range(len(pts)-1):
        a=pts[i]; b=pts[i+1]; ab=b-a; L2=ab@ab
        t=np.clip(((co-a)@ab)/L2,0,1); q=a+np.outer(t,ab); di=np.linalg.norm(co-q,axis=1)
        m=di<d; d[m]=di[m]; tt[m]=(acc+t[m]*segL[i])/tot
        acc+=segL[i]
    return d,tt

def polyline_dist2(co,pts):
    pts=np.array(pts)[:,[0,2]]; c2=co[:,[0,2]]
    return polyline_dist(np.c_[c2,np.zeros(len(c2))],np.c_[pts,np.zeros(len(pts))])

def band(d,w,soft=0.003):
    return 1-ss(w/2-soft,w/2,d)

def L(Jb,k,i=0): return np.array(Jb['P:'+k][i])

def build_suit(body,Jb,style='tactical',seed=1,look=None):
    look=look or {}
    me=body.data
    neckz=L(Jb,'neck01')[2]; collar_top=neckz+0.035
    ank=L(Jb,'foot.L')[2]; knee_z=L(Jb,'lowerleg01.L')[2]
    boot_top=ank+(knee_z-ank)*0.62
    def keep(me,co):
        hand=get_attr(me,'hand'); foot=get_attr(me,'foot'); head=get_attr(me,'headw'); neck=get_attr(me,'neck')
        k=(hand<0.5)&(co[:,2]<collar_top)&(head<0.5)
        k&=co[:,2]>boot_top-0.03
        return k
    ob=dup_part(body,'suit',keep,2)
    me=ob.data; co=get_co(me); nrm=get_no(me)
    n=len(co); d=np.full(n,0.006 if style=='tactical' else 0.009)
    hard=np.zeros(n); strap=np.zeros(n); tint=np.zeros(n); seam=np.zeros(n); quilt=np.zeros(n)
    uleg=get_attr(me,'uleg'); lleg=get_attr(me,'lleg'); uarm=get_attr(me,'uarm'); larm=get_attr(me,'larm'); torso=get_attr(me,'torso'); neck=get_attr(me,'neck')
    x,y,z=co[:,0],co[:,1],co[:,2]
    front=-nrm[:,1]; side=np.abs(nrm[:,0])
    waist=L(Jb,'root')[2]+0.03; chest=L(Jb,'spine01')[2]+0.0; sh=L(Jb,'clavicle.L',1)[2]
    crotch=L(Jb,'upperleg02.L')[2]-0.03
    is_torso=(torso+neck)>np.maximum.reduce([uleg,lleg,uarm,larm])
    # collar: stand collar
    col=ss(neckz-0.015,neckz+0.005,z)*(neck>0.3)
    d+=0.006*col; tint=np.maximum(tint,col*0.6)
    # centre zipper groove
    zip_=band(np.abs(x),0.008,0.002)*(front>0.3)*(z>crotch+0.02)*(z<collar_top)
    d-=0.0025*zip_; seam=np.maximum(seam,zip_)
    # side seams torso
    sseam=band(np.abs(np.abs(nrm[:,0])-0.97),0.04,0.01)*is_torso
    seam=np.maximum(seam,sseam*0.6)
    T=is_torso&(z>waist)&(z<chest+0.06)
    if style=='tactical':
        # chest pads with horizontal quilting (or armor plates)
        armor=look.get('armor',False)
        pecz0=chest-0.17; pecz1=chest+0.02
        for s in (1,-1):
            cx=0.085*s
            m=ss(0.075,0.06,np.abs(x-cx))*ss(pecz0,pecz0+0.015,z)*(1-ss(pecz1-0.015,pecz1,z))*(front>0.2)*T
            if armor:
                d+=0.016*m; hard=np.maximum(hard,(m>0.5)*1.0)
                g=band(np.abs(z-(pecz0+pecz1)/2),0.006,0.002)*m; d-=0.004*g; seam=np.maximum(seam,g)
            else:
                q=0.5+0.5*np.cos((z-pecz0)/0.028*2*np.pi)
                d+=m*(0.004+0.0025*q); quilt=np.maximum(quilt,m*q); tint=np.maximum(tint,m*0.4)
        # abdomen ribs
        ab=ss(0.12,0.09,np.abs(x))*ss(waist+0.03,waist+0.05,z)*(1-ss(pecz0-0.02,pecz0,z))*(front>0.3)*is_torso
        q=0.5+0.5*np.cos((z-waist)/0.03*2*np.pi)
        d+=ab*(0.003+0.0025*q); quilt=np.maximum(quilt,ab*q)
        if armor:
            d+=ab*0.01; hard=np.maximum(hard,ab>0.5)
        # harness straps (front Y) : shoulder -> chest -> belt
        for s in (1,-1):
            if look.get('no_front'): pts=[[9,0,9],[9.1,0,9]]
            else: pts=[[0.085*s,0,sh+0.08],[0.095*s,0,chest-0.05],[0.09*s,0,chest-0.17],[0.11*s,0,waist+0.02]]
            dd,_=polyline_dist2(co,pts); b=band(dd,0.042,0.004)*is_torso*(nrm[:,1]<0.0)*(y<0.02)
            strap=np.maximum(strap,b)
            # back straps
            pts=[[0.085*s,0,sh+0.08],[0.15*s,0,chest-0.1],[0.13*s,0,waist+0.02]]
            dd,_=polyline_dist2(co,pts); b=band(dd,0.042,0.004)*is_torso*(nrm[:,1]>0.0)*(y>0.0)
            strap=np.maximum(strap,b)
        # chest cross strap
        dd,_=polyline_dist2(co,[[-0.12,0,chest-0.12],[0.12,0,chest-0.12]]); b=band(dd,0.035,0.004)*(front>0.4)*T
        if not look.get('no_cross'): strap=np.maximum(strap,b)
        # back unit (ribbed pad)
        bk=ss(0.14,0.12,np.abs(x))*ss(waist+0.06,waist+0.1,z)*(1-ss(sh-0.06,sh-0.02,z))*(front<-0.3)*is_torso
        rib=0.5+0.5*np.cos(x/0.045*2*np.pi)
        d+=bk*(0.028+0.01*rib)*ss(0,1,bk*1.0); quilt=np.maximum(quilt,bk*rib); tint=np.maximum(tint,bk*0.8)
        hz=band(np.abs(z-(waist+sh)/2),0.008)*bk; d-=0.006*hz; seam=np.maximum(seam,hz)
    else:
        # coverall: chest zip pockets (diagonal grooves), shoulder yoke seam
        for s in (1,-1):
            dd,_=polyline_dist2(co,[[0.04*s,0,chest-0.04],[0.12*s,0,chest-0.1]]); g=band(dd,0.006)*(front>0.4)*T
            d-=0.002*g; seam=np.maximum(seam,g)
        yk=band(np.abs(z-(chest-0.02)),0.006)*is_torso; seam=np.maximum(seam,yk*0.7)
        # loose fabric folds
        fold=np.sin(z*53+x*20)*0.5+np.sin(z*23-x*40)*0.5
        d+=0.0012*fold*(1-ss(0.5,1,col))
    # belt
    bz=waist-0.005 if style=='tactical' else waist-0.01
    belt=band(np.abs(z-bz),0.05 if style=='tactical' else 0.042,0.003)*is_torso
    d+=0.006*belt; strap=np.maximum(strap,belt)
    # ---- arms
    for s,sfx in ((1,'L'),(-1,'R')):
        A=L(Jb,f'upperarm01.{sfx}'); E=L(Jb,f'lowerarm01.{sfx}'); W=L(Jb,f'wrist.{sfx}')
        t,rn,u=seg_coords(co,A,E); ua=(uarm>0.5)&(s*x>0.05)
        outer=rn[:,0]*s
        cap=(1-ss(0.2,0.32,t))*ss(-0.2,0.2,outer)*ua
        if style=='tactical':
            q=0.5+0.5*np.cos(t/0.12*2*np.pi)
            d+=cap*(0.006+0.003*q); quilt=np.maximum(quilt,cap*q); tint=np.maximum(tint,cap*0.5)
            seg=ss(0.35,0.4,t)*(1-ss(0.85,0.9,t))*ua; q=0.5+0.5*np.cos(t/0.11*2*np.pi)
            d+=seg*0.003*q; quilt=np.maximum(quilt,seg*q*0.7)
        t2,rn2,u2=seg_coords(co,E,W); la=(larm>0.5)&(s*x>0.05)
        if style=='tactical':
            q=0.5+0.5*np.cos(t2/0.09*2*np.pi)
            fm=ss(0.15,0.2,t2)*(1-ss(0.8,0.88,t2))*la
            d+=fm*(0.002+0.0025*q); quilt=np.maximum(quilt,fm*q)
            # elbow pad (back of elbow)
            back=-(rn2@np.array([0,-1,0]))
            el=(1-ss(0.06,0.09,np.linalg.norm(co-E,axis=1)))*(back>-0.1)
            d+=el*0.008; hard=np.maximum(hard,el>0.5)
        # cuff
        cf=ss(0.88,0.92,t2)*la; d+=cf*0.004; tint=np.maximum(tint,cf)
    # ---- legs
    for s,sfx in ((1,'L'),(-1,'R')):
        Hh=L(Jb,f'upperleg01.{sfx}'); K=L(Jb,f'lowerleg01.{sfx}'); Ak=L(Jb,f'foot.{sfx}')
        t,rn,u=seg_coords(co,Hh,K); ul=(uleg>0.4)&(s*x>-0.02)&~is_torso
        fr=-rn[:,1]; outer=rn[:,0]*s
        t2,rn2,u2=seg_coords(co,K,Ak); ll=(lleg>0.4)&(s*x>-0.02)
        fr2=-rn2[:,1]
        if style=='tactical':
            # thigh harness loop
            loop=band(np.abs(t-0.28-0.1*(1-outer)*0.5),0.04,0.004)*ul
            if not look.get('no_legloop'): strap=np.maximum(strap,loop)
            # G-suit ribs front/side
            gs=ss(0.38,0.42,t)*(1-ss(0.82,0.86,t))*ss(-0.6,-0.2,fr+outer*0.4)*ul
            q=0.5+0.5*np.cos(t/0.085*2*np.pi)
            d+=gs*(0.004+0.003*q); quilt=np.maximum(quilt,gs*q); tint=np.maximum(tint,gs*0.6)
            # side cargo pocket
            pk=ss(0.4,0.45,t)*(1-ss(0.72,0.76,t))*ss(0.55,0.7,outer)*ul
            d+=pk*0.009; tint=np.maximum(tint,pk*0.3)
            pe=band(np.abs(t-0.45),0.01)*ss(0.55,0.7,outer)*ul; seam=np.maximum(seam,pe)
        else:
            pk=ss(0.35,0.4,t)*(1-ss(0.7,0.74,t))*ss(0.5,0.65,outer)*ul
            d+=pk*0.006; seam=np.maximum(seam,band(np.abs(t-0.4),0.008)*ss(0.5,0.65,outer)*ul)
            d+=(0.0012*np.sin(t*37+outer*3)+0.001*np.sin(t*13-outer*5))*ul
        # knee pad
        kd=np.linalg.norm((co-K)*np.array([1.2,1,0.75]),axis=1)
        kp=(1-ss(0.06,0.075,kd))*(np.minimum(fr,fr2)>-0.2)*(ul|ll)
        kp=kp*(-nrm[:,1]>0.1)
        kh=0.016 if style=='tactical' else 0.007
        d+=kp*kh; hard=np.maximum(hard,kp>0.5) if style=='tactical' else hard
        kg=band(np.abs(z-K[2]+0.01),0.006)*kp; d-=kg*0.005; seam=np.maximum(seam,kg)
        if style=='tactical':
            # shin panel
            sp=ss(0.18,0.25,t2)*ss(0.3,0.5,fr2)*ll
            d+=sp*0.007; tint=np.maximum(tint,sp*0.5)
            q=0.5+0.5*np.cos(t2/0.07*2*np.pi); d+=sp*0.002*q
            # outer leg seam
        sm=band(np.abs(outer-1.0),0.05)*(ul|ll); seam=np.maximum(seam,sm*0.6)
    # straps raise
    d+=strap*0.006
    # apply
    co2=co+nrm*d[:,None]
    me.vertices.foreach_set('co',co2.ravel()); me.update()
    for k,a in (('hard',hard),('strap',strap),('tint',tint),('seam',seam),('quilt',quilt)): set_attr(me,k,a)
    sol=ob.modifiers.new('sol','SOLIDIFY'); sol.thickness=0.003; sol.offset=-1
    sm=ob.modifiers.new('sub','SUBSURF'); sm.levels=0; sm.render_levels=1
    ob.data.materials.append(suit_mat(look.get('color',(0.016,0.019,0.025,1))))
    bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active=ob; bpy.ops.object.shade_smooth()
    return ob

def suit_mat(color):
    m,nt,p=M.new('suit'); Lk=nt.links
    at=lambda k:M.attr(nt,k)
    c=M.mix(nt,M.mathn(nt,'MULTIPLY',at('tint'),0.6),color,tuple(x*1.35 for x in color[:3])+(1,))
    c=M.mix(nt,at('strap'),c,(0.018,0.02,0.024,1))
    c=M.mix(nt,M.mathn(nt,'MULTIPLY',at('hard'),0.9),c,(0.045,0.05,0.058,1))
    c=M.mix(nt,M.mathn(nt,'MULTIPLY',at('seam'),0.6),c,(0.008,0.009,0.011,1))
    # leather grain
    vo=M._n(nt,'ShaderNodeTexVoronoi'); vo.inputs['Scale'].default_value=900
    ns=M._n(nt,'ShaderNodeTexNoise'); ns.inputs['Scale'].default_value=12; ns.inputs['Detail'].default_value=4
    c=M.mix(nt,M.mathn(nt,'MULTIPLY',ns.outputs['Fac'],0.35),c,tuple(x*0.75 for x in color[:3])+(1,))
    Lk.new(c,p.inputs['Base Color'])
    r=M.mathn(nt,'ADD',M.mathn(nt,'MULTIPLY',ns.outputs['Fac'],0.2),0.5)
    r=M.mathn(nt,'ADD',r,M.mathn(nt,'MULTIPLY',at('strap'),0.35))
    r=M.mathn(nt,'ADD',r,M.mathn(nt,'MULTIPLY',at('hard'),-0.05))
    Lk.new(r,p.inputs['Roughness'])
    p.inputs['Coat Weight'].default_value=0.06; p.inputs['Coat Roughness'].default_value=0.3
    p.inputs['Sheen Weight'].default_value=0.0
    # webbing texture on straps + grain bump + seam stitch
    wave=M._n(nt,'ShaderNodeTexWave'); wave.inputs['Scale'].default_value=600; wave.bands_direction='Z'
    h=M.mathn(nt,'ADD',M.mathn(nt,'MULTIPLY',vo.outputs['Distance'],0.3),M.mathn(nt,'MULTIPLY',M.mathn(nt,'MULTIPLY',wave.outputs['Fac'],at('strap')),0.5))
    bp=M._n(nt,'ShaderNodeBump'); bp.inputs['Strength'].default_value=0.12; bp.inputs['Distance'].default_value=0.0006
    Lk.new(h,bp.inputs['Height']); Lk.new(bp.outputs['Normal'],p.inputs['Normal'])
    return m

def build_boots(body,Jb,color=(0.012,0.012,0.014,1)):
    ank=L(Jb,'foot.L')[2]; knee_z=L(Jb,'lowerleg01.L')[2]; top=ank+(knee_z-ank)*0.7
    def keep(me,co):
        return (co[:,2]<top+0.005)&(get_attr(me,'uleg')<0.5)&(get_attr(me,'hand')<0.1)
    ob=dup_part(body,'boots',keep,0)
    me=ob.data
    bpy.context.view_layer.objects.active=ob; bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True)
    co=get_co(me); nrm=get_no(me); me.vertices.foreach_set('co',(co+nrm*0.006).ravel()); me.update()
    so=ob.modifiers.new('so','SOLIDIFY'); so.thickness=0.012; so.offset=-1; so.use_rim=True
    bpy.ops.object.modifier_apply(modifier='so')
    rm=ob.modifiers.new('rm','REMESH'); rm.mode='VOXEL'; rm.voxel_size=0.006
    bpy.ops.object.modifier_apply(modifier='rm')
    sm=ob.modifiers.new('sm','SMOOTH'); sm.factor=0.8; sm.iterations=12
    bpy.ops.object.modifier_apply(modifier='sm')
    co=get_co(me); nrm=get_no(me)
    foot=(co[:,2]<ank+0.03)*1.0
    d=0.010+0.0*foot
    # strap rings on shaft
    sh=(co[:,2]>ank+0.06)
    d+=sh*0.002*(np.cos((co[:,2]-ank)/0.06*2*np.pi)>0.6)
    co2=co+nrm*d[:,None]
    co2[:,2]=np.maximum(co2[:,2],0.004)
    me.vertices.foreach_set('co',co2.ravel()); me.update()
    set_attr(me,'shaft',sh*1.0)
    s=ob.modifiers.new('sub','SUBSURF'); s.levels=0; s.render_levels=1
    m,nt,p=M.new('boot'); p.inputs['Base Color'].default_value=color; p.inputs['Roughness'].default_value=0.3; p.inputs['Coat Weight'].default_value=0.3
    ob.data.materials.append(m); bpy.ops.object.shade_smooth()
    # soles
    for s_ in (1,-1):
        pts=co2[(co2[:,2]<0.035)&(co2[:,0]*s_>0)]
        if len(pts)<3: continue
        from scipy.spatial import ConvexHull
        hull=ConvexHull(pts[:,:2]); poly=pts[hull.vertices,:2]
        c=poly.mean(0); poly=c+(poly-c)*1.06
        bm=bmesh.new()
        vs=[bm.verts.new((p[0],p[1],0.012)) for p in poly]
        f=bm.faces.new(vs)
        r=bmesh.ops.extrude_face_region(bm,geom=[f]); nv=[e for e in r['geom'] if isinstance(e,bmesh.types.BMVert)]
        bmesh.ops.translate(bm,verts=nv,vec=(0,0,-0.034))
        mes=bpy.data.meshes.new('sole'); bm.to_mesh(mes); bm.free()
        so=bpy.data.objects.new('sole',mes); bpy.context.collection.objects.link(so)
        bv=so.modifiers.new('bv','BEVEL'); bv.width=0.004; bv.segments=2
        ms,nts,ps=M.new('sole'); ps.inputs['Base Color'].default_value=(0.008,0.008,0.008,1); ps.inputs['Roughness'].default_value=0.7
        so.data.materials.append(ms)
    return ob

def build_gloves(body,color=(0.01,0.01,0.012,1)):
    def keep(me,co): return get_attr(me,'hand')>0.25
    ob=dup_part(body,'gloves',keep,1)
    me=ob.data; co=get_co(me); nrm=get_no(me)
    co2=co+nrm*0.0018; me.vertices.foreach_set('co',co2.ravel()); me.update()
    sol=ob.modifiers.new('sol','SOLIDIFY'); sol.thickness=0.002; sol.offset=-1
    s=ob.modifiers.new('sub','SUBSURF'); s.levels=1; s.render_levels=1
    m,nt,p=M.new('glove'); p.inputs['Base Color'].default_value=color; p.inputs['Roughness'].default_value=0.5; p.inputs['Coat Weight'].default_value=0.1
    ob.data.materials.append(m)
    bpy.context.view_layer.objects.active=ob; bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.ops.object.shade_smooth()
    return ob
