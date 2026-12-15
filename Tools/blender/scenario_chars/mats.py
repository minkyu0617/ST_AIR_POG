import bpy
def _n(nt,t,loc=(0,0),**kw):
    n=nt.nodes.new(t); n.location=loc
    for k,v in kw.items(): setattr(n,k,v)
    return n
def attr(nt,name,loc=(0,0)):
    a=_n(nt,'ShaderNodeAttribute',loc); a.attribute_name=name; return a.outputs['Fac']
def mix(nt,fac,a,b,loc=(0,0)):
    m=_n(nt,'ShaderNodeMix',loc); m.data_type='RGBA'
    nt.links.new(fac,m.inputs['Factor']) if not isinstance(fac,(int,float)) else None
    if isinstance(fac,(int,float)): m.inputs['Factor'].default_value=fac
    for i,x in ((6,a),(7,b)):
        if isinstance(x,tuple): m.inputs[i].default_value=x
        else: nt.links.new(x,m.inputs[i])
    return m.outputs[2]
def mathn(nt,op,a,b=None,loc=(0,0),clamp=False):
    m=_n(nt,'ShaderNodeMath',loc); m.operation=op; m.use_clamp=clamp
    for i,x in enumerate((a,b)):
        if x is None: continue
        if isinstance(x,(int,float)): m.inputs[i].default_value=x
        else: nt.links.new(x,m.inputs[i])
    return m.outputs[0]
def new(name):
    m=bpy.data.materials.new(name); m.use_nodes=True
    nt=m.node_tree; p=nt.nodes['Principled BSDF']; return m,nt,p

def skin(name,tone,lip,blush=0.3,stubble=0.0,rough=0.55):
    m,nt,p=new(name); L=nt.links
    # base variation noise
    noi=_n(nt,'ShaderNodeTexNoise',(-1200,300)); noi.inputs['Scale'].default_value=40; noi.inputs['Detail'].default_value=6
    nf=mathn(nt,'MULTIPLY',noi.outputs['Fac'],0.25)
    c=mix(nt,nf,tone,tuple(x*0.82 for x in tone[:3])+(1,))
    # cheeks / blush
    ch=mathn(nt,'MULTIPLY',attr(nt,'cheek'),blush)
    c=mix(nt,ch,c,(tone[0]*1.05,tone[1]*0.62,tone[2]*0.58,1))
    # eyelids slightly darker/redder
    ld=mathn(nt,'MULTIPLY',attr(nt,'lid'),0.35)
    c=mix(nt,ld,c,(tone[0]*0.8,tone[1]*0.55,tone[2]*0.55,1))
    # lips: sharpen region weight
    lw=attr(nt,'lip')
    lp=_n(nt,'ShaderNodeMapRange',(-400,-300)); L.new(lw,lp.inputs['Value']); lp.inputs[1].default_value=0.72; lp.inputs[2].default_value=0.92
    c=mix(nt,lp.outputs[0],c,lip)
    if stubble>0:
        sn=_n(nt,'ShaderNodeTexNoise',(-1200,-400)); sn.inputs['Scale'].default_value=900; sn.inputs['Detail'].default_value=2
        jaw=attr(nt,'jaw'); 
        sm=_n(nt,'ShaderNodeMapRange'); L.new(jaw,sm.inputs['Value']); sm.inputs[1].default_value=0.15; sm.inputs[2].default_value=0.6
        notlip=mathn(nt,'SUBTRACT',1.0,lp.outputs[0],clamp=True)
        f=mathn(nt,'MULTIPLY',sm.outputs[0],notlip); f=mathn(nt,'MULTIPLY',f,stubble)
        f=mathn(nt,'MULTIPLY',f,mathn(nt,'GREATER_THAN',sn.outputs['Fac'],0.45))
        c=mix(nt,f,c,(0.12,0.09,0.075,1))
    L.new(c,p.inputs['Base Color'])
    p.inputs['Subsurface Weight'].default_value=0.15
    p.inputs['Subsurface Radius'].default_value=(1.0,0.4,0.25)
    p.inputs['Subsurface Scale'].default_value=0.012
    p.inputs['Roughness'].default_value=rough
    p.inputs['Specular IOR Level'].default_value=0.3
    rl=mathn(nt,'MULTIPLY',lp.outputs[0],-0.12); rl=mathn(nt,'ADD',rl,rough)
    L.new(rl,p.inputs['Roughness'])
    # pores bump
    pn=_n(nt,'ShaderNodeTexVoronoi',(-900,-700)); pn.inputs['Scale'].default_value=2500
    bn=_n(nt,'ShaderNodeBump',(-300,-700)); bn.inputs['Strength'].default_value=0.06; bn.inputs['Distance'].default_value=0.0005
    L.new(pn.outputs['Distance'],bn.inputs['Height']); L.new(bn.outputs['Normal'],p.inputs['Normal'])
    return m

def hair(name,color,melanin=None,rough=0.32,coat=0.0):
    m=bpy.data.materials.new(name); m.use_nodes=True; nt=m.node_tree
    for n in list(nt.nodes):
        if n.type!='OUTPUT_MATERIAL': nt.nodes.remove(n)
    h=_n(nt,'ShaderNodeBsdfHairPrincipled',(-300,0))
    if len(color)==3:
        h.parametrization='COLOR'; h.inputs['Color'].default_value=(*color,1)
    else:
        h.parametrization='MELANIN'
        h.inputs['Melanin'].default_value=color[0]; h.inputs['Melanin Redness'].default_value=color[1]
    h.inputs['Roughness'].default_value=rough; h.inputs['Radial Roughness'].default_value=0.4
    for k,v in (('Random Color',0.12),('Random Roughness',0.2)):
        if k in h.inputs: h.inputs[k].default_value=v
    if coat: h.inputs['Coat'].default_value=coat
    nt.links.new(h.outputs[0],nt.nodes['Material Output'].inputs[0])
    return m

def simple(name,color,rough=0.5,metal=0.0,coat=0.0,emit=None,estr=0.0):
    m,nt,p=new(name)
    p.inputs['Base Color'].default_value=color; p.inputs['Roughness'].default_value=rough; p.inputs['Metallic'].default_value=metal
    if coat: p.inputs['Coat Weight'].default_value=coat
    if emit: p.inputs['Emission Color'].default_value=emit; p.inputs['Emission Strength'].default_value=estr
    return m
