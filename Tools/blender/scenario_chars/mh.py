import os, json, numpy as np, urllib.request
MH='/tmp/mh'
R='https://raw.githubusercontent.com/makehumancommunity/makehuman/master/makehuman/data/'
def fetch(rel):
    p=os.path.join(MH,rel)
    if not os.path.exists(p):
        os.makedirs(os.path.dirname(p),exist_ok=True)
        try:
            data=urllib.request.urlopen(R+rel).read()
        except Exception as e:
            open(p+'.missing','w').close(); return None
        open(p,'wb').write(data)
    return p
def load_obj():
    V=[];VT=[];F=[];FT=[];G=[];g=None
    for line in open(MH+'/3dobjs/base.obj'):
        if line.startswith('v '): V.append([float(x) for x in line.split()[1:4]])
        elif line.startswith('vt '): VT.append([float(x) for x in line.split()[1:3]])
        elif line.startswith('g '): g=line.split()[1]
        elif line.startswith('f '):
            idx=[p.split('/') for p in line.split()[1:]]
            F.append([int(a[0])-1 for a in idx]); FT.append([int(a[1])-1 for a in idx]); G.append(g)
    return np.array(V),np.array(VT),F,FT,G
def load_target(rel):
    p=fetch('targets/'+rel+'.target')
    if p is None:
        print('MISSING target',rel); return None
    if os.path.getsize(p)<10: return None
    I=[];D=[]
    for line in open(p):
        if line.startswith('#') or not line.strip(): continue
        a=line.split(); I.append(int(a[0])); D.append([float(x) for x in a[1:4]])
    if not I: return None
    return np.array(I),np.array(D)
def apply(V,rel,w):
    if abs(w)<1e-6: return
    t=load_target(rel)
    if t is None: return
    V[t[0]]+=w*t[1]
def mod(V,name,val):
    """name like 'nose/nose-width1' with decr/incr; val in -1..1; or single 'head/head-oval' 0..1"""
    if '|' in name:
        base,lo,hi=name.split('|')
        if val>0: apply(V,f'{base}-{hi}',val)
        else: apply(V,f'{base}-{lo}',-val)
    else: apply(V,name,val)
def macro(V,gender,muscle,weight,height,prop=1.0,eth=None,age=0.5):
    gw={'female':1-gender,'male':gender}
    eth=eth or {'caucasian':1.0}
    if age<=0.5: aw={'young':1.0}
    else: aw={'young':1-(age-0.5)*2,'old':(age-0.5)*2}
    def tri(v):
        return ({'min':1-2*v,'average':2*v,'max':0} if v<0.5 else {'min':0,'average':2-2*v,'max':2*v-1})
    mw={k+'muscle':x for k,x in tri(muscle).items()}
    ww={k+'weight':x for k,x in tri(weight).items()}
    for e,ew in eth.items():
        for g,a in gw.items():
            for ag,b in aw.items(): apply(V,f'macrodetails/{e}-{g}-{ag}',ew*a*b)
    for g,a in gw.items():
      for ag,d in aw.items():
        for m,b in mw.items():
            for w_,c in ww.items():
                p=a*b*c*d
                if p<1e-4: continue
                apply(V,f'macrodetails/universal-{g}-{ag}-{m}-{w_}',p)
                if height>0.5: apply(V,f'macrodetails/height/{g}-{ag}-{m}-{w_}-maxheight',p*(height-0.5)*2)
                elif height<0.5: apply(V,f'macrodetails/height/{g}-{ag}-{m}-{w_}-minheight',p*(0.5-height)*2)
                if prop>0.5: apply(V,f'macrodetails/proportions/{g}-{ag}-{m}-{w_}-idealproportions',p*(prop-0.5)*2)
def joints(V):
    sk=json.load(open(MH+'/rigs/default.mhskel'))
    J={k:V[v].mean(0) for k,v in sk['joints'].items()}
    return sk,J
def fit_proxy(V,mhclo):
    """returns verts of proxy fitted to V"""
    lines=open(mhclo).read().split('\n')
    i=[n for n,l in enumerate(lines) if l.startswith('verts')][0]
    sc={}
    for l in lines:
        a=l.split()
        if a and a[0] in('x_scale','y_scale','z_scale'): sc[a[0][0]]=(int(a[1]),int(a[2]),float(a[3]))
    s=np.array([abs(V[sc[c][0]][k]-V[sc[c][1]][k])/sc[c][2] for k,c in enumerate('xyz')])
    out=[]
    for l in lines[i+1:]:
        a=l.split()
        if len(a)<9: 
            if len(a)==1: out.append(V[int(a[0])].copy())
            continue
        ids=[int(x) for x in a[:3]]; w=np.array([float(x) for x in a[3:6]]); o=np.array([float(x) for x in a[6:9]])
        out.append((V[ids]*w[:,None]).sum(0)+o*s)
    return np.array(out)
