import bpy, bmesh, json, math, numpy as np, sys
from mathutils import Vector, Matrix, Quaternion
sys.path.insert(0,'/tmp/work/scripts')
import mh
S=0.1
def to_bl(V):  # MH (x,y,z) y-up z-forward -> blender meters, facing -Y
    V=np.asarray(V)
    return np.stack([V[...,0]*S, -V[...,2]*S, V[...,1]*S],-1)

def build_V(p):
    V,VT,F,FT,G=mh.load_obj()
    V=V.copy()
    mh.macro(V,p['gender'],p['muscle'],p['weight'],p['height'],p.get('prop',1.0),p.get('eth'),p.get('age',0.5))
    for k,v in p.get('mods',{}).items(): mh.mod(V,k,v)
    return V,VT,F,FT,G

def make_mesh(name,V,VT,F,FT,G,groups=('body',)):
    sel=[i for i,g in enumerate(G) if g in groups]
    used=sorted({v for i in sel for v in F[i]})
    remap={v:n for n,v in enumerate(used)}
    me=bpy.data.meshes.new(name)
    Vb=to_bl(V[used])
    faces=[[remap[v] for v in F[i]] for i in sel]
    me.from_pydata(Vb.tolist(),[],faces)
    uv=me.uv_layers.new(name='UVMap')
    loops=[]
    for i in sel: loops+=FT[i]
    uv.data.foreach_set('uv',np.array(VT)[loops].ravel())
    me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
    ob=bpy.data.objects.new(name,me); bpy.context.collection.objects.link(ob)
    return ob,np.array(used),remap

def rig(name,V,used,remap,ob):
    sk,J=mh.joints(V)
    w=json.load(open(mh.MH+'/rigs/default_weights.mhw'))['weights']
    arm=bpy.data.armatures.new(name+'_rig'); ao=bpy.data.objects.new(name+'_rig',arm)
    bpy.context.collection.objects.link(ao)
    bpy.context.view_layer.objects.active=ao
    bpy.ops.object.mode_set(mode='EDIT')
    for bn,b in sk['bones'].items():
        eb=arm.edit_bones.new(bn)
        eb.head=Vector(to_bl(J[b['head']])); eb.tail=Vector(to_bl(J[b['tail']]))
        if (eb.tail-eb.head).length<1e-4: eb.tail=eb.head+Vector((0,0,0.01))
    for bn,b in sk['bones'].items():
        if b['parent']: arm.edit_bones[bn].parent=arm.edit_bones[b['parent']]
    bpy.ops.object.mode_set(mode='OBJECT')
    for bn,lst in w.items():
        vg=ob.vertex_groups.new(name=bn)
        for vi,wt in lst:
            if vi in remap: vg.add([remap[vi]],wt,'REPLACE')
    m=ob.modifiers.new('arm','ARMATURE'); m.object=ao
    return ao,J

def rot_world(ao,bone,axis,deg):
    """rotate pose bone about a world axis through its head"""
    pb=ao.pose.bones[bone]
    bpy.context.view_layer.update()
    M=pb.matrix.copy()
    R=Matrix.Rotation(math.radians(deg),4,Vector(axis))
    head=M.to_translation()
    newM=Matrix.Translation(head)@R@Matrix.Translation(-head)@M
    pb.matrix=newM
    bpy.context.view_layer.update()

def apply_arm(ob):
    bpy.context.view_layer.objects.active=ob
    for o in bpy.context.selected_objects: o.select_set(False)
    ob.select_set(True)
    bpy.ops.object.modifier_apply(modifier='arm')

def pose_relaxed(ao,arm_down=38,elbow=-35,legs_in=4.5):
    for s,sg in (('L',1),('R',-1)):
        rot_world(ao,f'shoulder01.{s}',(0,sg,0),arm_down*0.12)
        rot_world(ao,f'upperarm01.{s}',(0,sg,0),arm_down*0.88)
        rot_world(ao,f'lowerarm01.{s}',(1,0,0),-elbow)   # forearm forward
        # turn palms toward thighs
    for s,sg in (('L',1),('R',-1)):
        rot_world(ao,f'upperleg01.{s}',(0,sg,0),legs_in)

def scene_setup(res=(1000,1600),samples=96):
    sc=bpy.context.scene
    sc.render.engine='CYCLES'; sc.cycles.samples=samples; sc.cycles.use_denoising=True
    sc.cycles.device='CPU'
    sc.render.resolution_x,sc.render.resolution_y=res
    sc.view_settings.view_transform='AgX'; sc.view_settings.look='AgX - Medium High Contrast'
    sc.cycles.max_bounces=8
    w=bpy.data.worlds.new('w'); sc.world=w; w.use_nodes=True
    bg=w.node_tree.nodes['Background']; bg.inputs[0].default_value=(0.02,0.025,0.032,1); bg.inputs[1].default_value=1.0
    return sc

def light(name,typ,loc,rot,energy,color=(1,1,1),size=1.0):
    ld=bpy.data.lights.new(name,typ); ld.energy=energy; ld.color=color
    if typ=='AREA': ld.size=size
    lo=bpy.data.objects.new(name,ld); lo.location=loc; lo.rotation_euler=[math.radians(a) for a in rot]
    bpy.context.collection.objects.link(lo); return lo

def look_at(ob,target):
    d=Vector(target)-ob.location
    ob.rotation_euler=d.to_track_quat('-Z','Y').to_euler()

def camera(loc,target,lens=85):
    cd=bpy.data.cameras.new('cam'); cd.lens=lens
    co=bpy.data.objects.new('cam',cd); co.location=loc; bpy.context.collection.objects.link(co)
    look_at(co,target); bpy.context.scene.camera=co; return co
