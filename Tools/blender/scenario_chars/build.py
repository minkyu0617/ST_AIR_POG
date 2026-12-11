import bpy,sys,math,numpy as np,time,json,os
sys.path.insert(0,'/tmp/work/scripts')
import human as H, char as C, mats as M, suit as S, acc as A
from mathutils import Vector
CH=sys.argv[sys.argv.index('--')+1] if '--' in sys.argv else os.environ.get('CH','jack')
Q=os.environ.get('Q','final')
SAMPLES=int(os.environ.get('SAMPLES','64'))
OUT='/tmp/work/out/'+CH; os.makedirs(OUT,exist_ok=True)
CFG={
'jack':dict(P={'gender':1.0,'muscle':0.65,'weight':0.5,'height':0.7,'eth':{'caucasian':0.85,'african':0.1,'asian':0.05},
  'mods':{'head/head-square':0.35,'chin/chin-width|decr|incr':0.3,'chin/chin-prominent|decr|incr':0.35,'chin/chin-bones|decr|incr':0.3,
  'cheek/l-cheek-bones|decr|incr':0.3,'cheek/r-cheek-bones|decr|incr':0.3,'nose/nose-hump|decr|incr':0.2,'nose/nose-width1|decr|incr':-0.15,
  'eyebrows/eyebrows-trans|down|up':-0.25,'neck/neck-scale-horiz|decr|incr':0.3,'torso/torso-vshape|decr|incr':0.5,
  'eyes/l-eye-height2|decr|incr':-0.2,'eyes/r-eye-height2|decr|incr':-0.2,'mouth/mouth-upperlip-volume|decr|incr':-0.2,'head/head-fat|decr|incr':-0.3}},
  tone=(0.36,0.19,0.12,1),lip=(0.26,0.09,0.07,1),stub=0.3,iris=(0.07,0.1,0.13,1),hair=('short',(0.9,0.12)),
  suit='tactical',look={},flag='flag_us',name='LANCER',chest='emb_glow',helm_side=-1),
'jane':dict(P={'gender':0.0,'muscle':0.5,'weight':0.42,'height':0.6,'eth':{'caucasian':0.8,'asian':0.1,'african':0.1},
  'mods':{'head/head-oval':0.5,'eyes/l-eye-scale|decr|incr':0.2,'eyes/r-eye-scale|decr|incr':0.2,'mouth/mouth-upperlip-volume|decr|incr':0.25,
  'mouth/mouth-lowerlip-volume|decr|incr':0.25,'nose/nose-scale-horiz|decr|incr':-0.2,'nose/nose-point-width|decr|incr':-0.2,'chin/chin-width|decr|incr':-0.2,
  'cheek/l-cheek-bones|decr|incr':0.3,'cheek/r-cheek-bones|decr|incr':0.3,'eyebrows/eyebrows-angle|down|up':0.2,'neck/neck-scale-horiz|decr|incr':-0.2}},
  tone=(0.38,0.2,0.13,1),lip=(0.3,0.08,0.07,1),stub=0,iris=(0.16,0.08,0.04,1),hair=('pony',(0.9,0.3)),
  suit='tactical',look={'no_front':True,'no_cross':True,'no_legloop':True},flag='flag_us',name='HALO',chest='emb_hawks',helm_side=1),
'doyun':dict(P={'gender':1.0,'muscle':0.85,'weight':0.72,'height':0.45,'eth':{'asian':0.92,'caucasian':0.08},
  'age':0.6,'mods':{'head/head-round':0.4,'head/head-fat|decr|incr':0.1,'head/head-age|decr|incr':0.4,'chin/chin-prominent|decr|incr':0.2,'head/head-scale-horiz|decr|incr':0.15,'neck/neck-scale-horiz|decr|incr':0.7,
  'neck/neck-scale-depth|decr|incr':0.5,'nose/nose-scale-horiz|decr|incr':0.25,'nose/nose-flaring|decr|incr':0.2,'eyes/l-eye-height2|decr|incr':-0.3,
  'eyes/r-eye-height2|decr|incr':-0.3,'eyebrows/eyebrows-trans|down|up':-0.3,'chin/chin-width|decr|incr':0.4,'cheek/l-cheek-volume|decr|incr':0.15,
  'cheek/r-cheek-volume|decr|incr':0.15,'torso/torso-scale-horiz|decr|incr':0.3,'torso/torso-vshape|decr|incr':0.3}},
  tone=(0.34,0.19,0.11,1),lip=(0.24,0.1,0.07,1),stub=0.55,iris=(0.07,0.04,0.025,1),hair=('short_k',(0.97,0.1)),
  suit='tactical',look={'armor':True},flag='flag_kr',name='BOULDER',chest='emb_hawks',helm_side=-1),
'isaac':dict(P={'gender':1.0,'muscle':0.45,'weight':0.5,'height':0.65,'age':0.8,'eth':{'african':0.92,'caucasian':0.08},
  'mods':{'head/head-oval':0.4,'nose/nose-scale-horiz|decr|incr':0.3,'nose/nose-flaring|decr|incr':0.3,'mouth/mouth-scale-horiz|decr|incr':0.15,
  'forehead/forehead-scale-vert|decr|incr':0.3,'cheek/l-cheek-bones|decr|incr':0.3,'cheek/r-cheek-bones|decr|incr':0.3,'neck/neck-scale-horiz|decr|incr':-0.1}},
  tone=(0.14,0.072,0.045,1),lip=(0.1,0.045,0.035,1),stub=0,iris=(0.05,0.03,0.02,1),hair=('grey',(0.42,0.42,0.43)),
  suit='coverall',look={},flag='flag_us',name='BELL',chest='emb_hawks',helm_side=1),
}
c=CFG[CH]
bpy.ops.wm.read_factory_settings(use_empty=True)
t0=time.time()
ob,Jb,reg,data=C.build_body(CH,c['P'])
ob.data.materials.append(M.skin('skin',c['tone'],c['lip'],stubble=c['stub'],blush=0.35 if CH=='jane' else 0.2))
sub=ob.modifiers.new('sub','SUBSURF'); sub.levels=0; sub.render_levels=2
C.eyes(ob,data,Jb,c['iris'],CH)
# hair
kind,hc=c['hair']
hm=M.hair('hair',hc,rough=0.3 if kind!='grey' else 0.4)
if kind=='short':
    C.make_curves('hair',C.groom_short(ob,Jb,38000,0.075,0.016,0.022,lift_top=0.012,messy=0.25),0.00009,0.00004,hm)
elif kind=='short_k':
    C.make_curves('hair',C.groom_short(ob,Jb,40000,0.06,0.014,0.02,lift_top=0.016,messy=0.3,part_x=-0.03),0.0001,0.00005,hm)
elif kind=='grey':
    C.make_curves('hair',C.groom_short(ob,Jb,30000,0.009,0.006,0.003,lift_top=0.002,messy=0.5,front_e=8),0.00008,0.00004,hm)
    C.make_curves('beard',C.groom_beard(ob,Jb,16000,0.008),0.00008,0.00004,hm)
elif kind=='pony':
    st,Tp=C.groom_ponytail(ob,Jb)
    C.make_curves('hair',st,0.00007,0.00003,hm)
    bpy.ops.mesh.primitive_torus_add(major_radius=0.014,minor_radius=0.005,location=Tp+Vector((0,0.008,0)),rotation=(math.radians(70),0,0))
    bpy.context.active_object.data.materials.append(M.simple('tie',(0.01,0.01,0.01,1),0.5))
bm_=M.hair('brow',(min(1,hc[0]*0.9+0.08),hc[1]) if kind!='grey' else (0.3,0.3,0.3))
C.make_curves('brows',C.eyebrows(ob,Jb,count=550 if CH!='jane' else 420,thick=0.0045 if CH!='jane' else 0.0032,length=0.008 if CH!='jane' else 0.006),0.00008,0.00003,bm_)
print('hair',time.time()-t0)
su=S.build_suit(ob,Jb,c['suit'],look=c['look'])
bo=S.build_boots(ob,Jb); gl=S.build_gloves(ob)
bpy.context.view_layer.update()
# accessories
L=lambda k:np.array(Jb['P:'+k][0])
chest=L('spine01')[2]; sh=np.array(Jb['P:clavicle.L'][1])[2]
ua=lambda s:(L(f'upperarm01.{s}')+L(f'lowerarm01.{s}'))/2
pl=ua('L'); pr=ua('R')
A.patch(su,(pl[0]+0.4,pl[1],pl[2]+0.06),(-1,0,0),0.075,0.05,A.T+c['flag']+'.png',name='flagL')
A.patch(su,(pr[0]-0.4,pr[1],pr[2]+0.06),(1,0,0),0.08,0.08,A.T+'emb_hawks.png',name='embR',alpha=True)
A.patch(su,(0.095,-0.6,chest-0.06),(0,1,0),0.06,0.06,A.T+c['chest']+'.png',emit=(3.0 if c['chest']=='emb_glow' else 0),alpha=True,name='chestL')
A.patch(su,(-0.095,-0.6,chest-0.06),(0,1,0),0.085,0.03,A.T+f"name_{c['name']}.png",name='nameR')
bvh,_=A.bvh_eval(su)
waist=L('root')[2]+0.03-0.005
hit,n,_,_=bvh.ray_cast(Vector((0,-0.6,waist)),Vector((0,1,0)),2)
if hit: A.box('buckle',hit+n*0.006,(0.065,0.012,0.042 if c['suit']=='tactical' else 0.035),A.metal() if c['suit']=='coverall' else A.gunmetal())
if c['suit']=='tactical' and not c['look'].get('no_cross'):
    for s in (1,-1):
        hit,n,_,_=bvh.ray_cast(Vector((0.1*s,-0.6,chest-0.12)),Vector((0,1,0)),2)
        if hit: A.box('cb',hit+n*0.008,(0.035,0.01,0.03),A.gunmetal())
hit,n,_,_=bvh.ray_cast(Vector((0,-0.6,L('neck01')[2]-0.01)),Vector((0,1,0)),2)
if hit: A.box('zip',hit+n*0.004,(0.012,0.004,0.025),A.metal(),bevel=0.001)
# helmet near hand
hs=c['helm_side']; sfx='L' if hs>0 else 'R'; W=L(f'wrist.{sfx}')
A.helmet((W[0]+hs*0.1,W[1]-0.03,W[2]-0.07),rot_z=math.radians(-hs*70))
print('built',time.time()-t0)
# group into root for turning
root=bpy.data.objects.new('ROOT',None); bpy.context.collection.objects.link(root)
for o in list(bpy.context.scene.objects):
    if o is not root and o.parent is None: o.parent=root
# ---- stage
sc=H.scene_setup((900,1500),SAMPLES)
sc.cycles.use_adaptive_sampling=True
sc.view_settings.exposure=float(os.environ.get('EXPO','-1.0'))
bpy.ops.mesh.primitive_plane_add(size=30,location=(0,0,-0.022))
fl=bpy.context.active_object
m,nt,p=M.new('floor'); Lk=nt.links
tc=M._n(nt,'ShaderNodeTexCoord'); sep=M._n(nt,'ShaderNodeSeparateXYZ'); Lk.new(tc.outputs['Object'],sep.inputs[0])
fx=M.mathn(nt,'FRACT',M.mathn(nt,'MULTIPLY',sep.outputs['X'],1/0.05)); fy=M.mathn(nt,'FRACT',M.mathn(nt,'MULTIPLY',sep.outputs['Y'],1/0.012))
hole=M.mathn(nt,'MULTIPLY',M.mathn(nt,'GREATER_THAN',fx,0.12),M.mathn(nt,'GREATER_THAN',fy,0.4))
gx=M.mathn(nt,'FRACT',M.mathn(nt,'MULTIPLY',sep.outputs['X'],1/1.2)); gy=M.mathn(nt,'FRACT',M.mathn(nt,'MULTIPLY',sep.outputs['Y'],1/1.2))
frame=M.mathn(nt,'MAXIMUM',M.mathn(nt,'LESS_THAN',gx,0.04),M.mathn(nt,'LESS_THAN',gy,0.04))
hole=M.mathn(nt,'MULTIPLY',hole,M.mathn(nt,'SUBTRACT',1,frame))
col=M.mix(nt,hole,(0.015,0.017,0.02,1),(0.002,0.005,0.006,1))
Lk.new(col,p.inputs['Base Color']); p.inputs['Metallic'].default_value=0.6; p.inputs['Roughness'].default_value=0.55
fl.data.materials.append(m)
bpy.ops.mesh.primitive_plane_add(size=30,location=(0,6,5),rotation=(math.radians(90),0,0))
wl=bpy.context.active_object
m,nt,p=M.new('wall'); p.inputs['Base Color'].default_value=(0.025,0.035,0.05,1); p.inputs['Roughness'].default_value=0.8
wl.data.materials.append(m)
H.light('key','AREA',(-2.2,-3.2,3.2),(0,0,0),650,(1.0,0.97,0.93),size=2.0); H.look_at(bpy.data.objects['key'],(0,0,1.1))
H.light('rimL','AREA',(-2.5,2.8,2.6),(0,0,0),700,(0.7,0.82,1.0),size=1.2); H.look_at(bpy.data.objects['rimL'],(0,0,1.2))
H.light('rimR','AREA',(2.5,2.8,2.6),(0,0,0),700,(0.7,0.82,1.0),size=1.2); H.look_at(bpy.data.objects['rimR'],(0,0,1.2))
H.light('fill','AREA',(3.0,-2.5,1.4),(0,0,0),180,(0.8,0.88,1.0),size=3); H.look_at(bpy.data.objects['fill'],(0,0,1.0))
H.light('top','AREA',(0,0,4.0),(0,0,0),300,(0.85,0.92,1.0),size=1.5); H.look_at(bpy.data.objects['top'],(0,0,0))
sc.world.node_tree.nodes['Background'].inputs[0].default_value=(0.012,0.016,0.022,1)
top=max(v.co.z for v in ob.data.vertices)
cam=H.camera((0,-7.5,top*0.55),(0,0,top*0.5),80)
cam.data.lens=80*(1.0 if top>1.9 else 1.02)
views=[('front',0),('side',90),('back',180)] if Q=='final' else [('front',0)]
for nm,a in views:
    root.rotation_euler=(0,0,math.radians(-a))
    sc.render.filepath=f'{OUT}/{nm}.png'; bpy.ops.render.render(write_still=True)
    print('render',nm,time.time()-t0)
# face close-up
root.rotation_euler=(0,0,math.radians(-20))
sc.render.resolution_x,sc.render.resolution_y=900,900
_,_,em=C.head_frame(Jb)
cam.location=(0,-1.6,em.z+0.0); cam.data.lens=85; H.look_at(cam,(0,0,em.z-0.02))
sc.render.filepath=f'{OUT}/face.png'; bpy.ops.render.render(write_still=True)
print('done',time.time()-t0)
bpy.ops.wm.save_as_mainfile(filepath=f'{OUT}/{CH}.blend')
