import bpy,bmesh,math,numpy as np,sys
sys.path.insert(0,'/tmp/work/scripts')
from mathutils import Vector,Matrix
import mats as M
T='/tmp/work/tex/'
def img_mat(name,path,emit=0.0,rough=0.6,alpha=False):
    m,nt,p=M.new(name)
    tx=M._n(nt,'ShaderNodeTexImage'); tx.image=bpy.data.images.load(path)
    nt.links.new(tx.outputs['Color'],p.inputs['Base Color']); p.inputs['Roughness'].default_value=rough
    if emit:
        nt.links.new(tx.outputs['Color'],p.inputs['Emission Color']); p.inputs['Emission Strength'].default_value=emit
    if alpha: nt.links.new(tx.outputs['Alpha'],p.inputs['Alpha'])
    # fabric bump
    ns=M._n(nt,'ShaderNodeTexNoise'); ns.inputs['Scale'].default_value=400
    bp=M._n(nt,'ShaderNodeBump'); bp.inputs['Strength'].default_value=0.15
    nt.links.new(ns.outputs['Fac'],bp.inputs['Height']); nt.links.new(bp.outputs['Normal'],p.inputs['Normal'])
    return m
def bvh_eval(ob):
    from mathutils.bvhtree import BVHTree
    dg=bpy.context.evaluated_depsgraph_get()
    return BVHTree.FromObject(ob,dg),dg
def patch(target,origin,direction,w,h,imgpath,emit=0.0,alpha=False,offset=0.0025,up=(0,0,1),name='patch'):
    bvh,_=bvh_eval(target)
    hit,nrm,_,_=bvh.ray_cast(Vector(origin),Vector(direction).normalized(),2.0)
    if hit is None: print('patch miss',name); return None
    bpy.ops.mesh.primitive_grid_add(x_subdivisions=12,y_subdivisions=12,size=1)
    ob=bpy.context.active_object; ob.name=name
    ob.scale=(w,h,1)
    zax=nrm.normalized(); upv=Vector(up); xax=upv.cross(zax).normalized(); yax=zax.cross(xax)
    R=Matrix((xax,yax,zax)).transposed().to_4x4()
    ob.matrix_world=Matrix.Translation(hit+nrm*0.01)@R@Matrix.Diagonal((w,h,1,1))
    sw=ob.modifiers.new('sw','SHRINKWRAP'); sw.target=target; sw.wrap_method='PROJECT'; sw.use_negative_direction=True; sw.use_positive_direction=True; sw.offset=offset
    sw.use_project_z=True
    so=ob.modifiers.new('so','SOLIDIFY'); so.thickness=0.0015
    ob.data.materials.append(img_mat(name+'_m',imgpath,emit,alpha=alpha))
    if alpha:
        pass
    return ob
def box(name,loc,size,mat,rot=(0,0,0),bevel=0.002):
    bpy.ops.mesh.primitive_cube_add(size=1,location=loc,rotation=rot); o=bpy.context.active_object; o.name=name
    o.scale=size; bpy.ops.object.transform_apply(scale=True)
    b=o.modifiers.new('b','BEVEL'); b.width=bevel; b.segments=2
    o.data.materials.append(mat); return o
def metal(): return M.simple('metal',(0.5,0.5,0.52,1),rough=0.3,metal=1.0)
def gunmetal(): return M.simple('gun',(0.08,0.085,0.09,1),rough=0.35,metal=0.8)

def helmet(loc,scale=1.0,rot_z=0.0,shell=(0.035,0.04,0.05,1),name='helmet'):
    """flight helmet: shell (ellipsoid cut), dark visor, side bolts"""
    objs=[]
    bm=bmesh.new(); bmesh.ops.create_uvsphere(bm,u_segments=48,v_segments=32,radius=1)
    for v in bm.verts:
        v.co.x*=0.118; v.co.y*=0.14; v.co.z*=0.135
    # cut lower part / face opening
    rem=[v for v in bm.verts if v.co.z< -0.06 or (v.co.y< -0.02 and v.co.z< 0.035 and v.co.z>-0.075 and abs(v.co.x)<0.085) ]
    bmesh.ops.delete(bm,geom=rem,context='VERTS')
    me=bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    sh=bpy.data.objects.new(name,me); bpy.context.collection.objects.link(sh)
    so=sh.modifiers.new('so','SOLIDIFY'); so.thickness=0.008
    sb=sh.modifiers.new('sb','SUBSURF'); sb.levels=1; sb.render_levels=2
    m,nt,p=M.new('helm'); p.inputs['Base Color'].default_value=shell; p.inputs['Roughness'].default_value=0.25; p.inputs['Coat Weight'].default_value=0.8; p.inputs['Metallic'].default_value=0.4
    me.materials.append(m); objs.append(sh)
    for poly in me.polygons: poly.use_smooth=True
    # visor
    bm=bmesh.new(); bmesh.ops.create_uvsphere(bm,u_segments=48,v_segments=24,radius=1)
    for v in bm.verts: v.co.x*=0.125; v.co.y*=0.15; v.co.z*=0.14
    rem=[v for v in bm.verts if not (v.co.y< -0.03 and v.co.z<0.06 and v.co.z>-0.06)]
    bmesh.ops.delete(bm,geom=rem,context='VERTS')
    me2=bpy.data.meshes.new(name+'v'); bm.to_mesh(me2); bm.free()
    vi=bpy.data.objects.new(name+'_visor',me2); bpy.context.collection.objects.link(vi)
    vi.modifiers.new('so','SOLIDIFY').thickness=0.003
    s2=vi.modifiers.new('sb','SUBSURF'); s2.render_levels=2
    mv=M.simple('visor',(0.005,0.006,0.008,1),rough=0.03,metal=0.6,coat=1.0); me2.materials.append(mv)
    for poly in me2.polygons: poly.use_smooth=True
    objs.append(vi)
    # visor housing strip & bolts
    for s in (1,-1):
        bpy.ops.mesh.primitive_cylinder_add(radius=0.016,depth=0.012,location=(s*0.12,-0.02,0.0),rotation=(0,math.pi/2,0))
        b=bpy.context.active_object; b.data.materials.append(gunmetal()); objs.append(b)
    root=bpy.data.objects.new(name+'_root',None); bpy.context.collection.objects.link(root)
    for o in objs: o.parent=root
    root.location=loc; root.rotation_euler=(0,0,rot_z); root.scale=(scale,)*3
    return root
