"""Bake connectivity and rest offsets only. UE interpolates and shades the mesh."""
from pathlib import Path
import json
import numpy as np

root = Path(__file__).resolve().parent
src, dst = root.parent/'web/data', root/'Meshes'
dst.mkdir(exist_ok=True)
body = json.loads((src/'body.json').read_text('utf8'))
base = np.reshape(body['pos'],(-1,3))
uv = np.reshape(body['uv'],(-1,2))
shape = np.reshape(body['shape'],(-1,3))
show = np.array(body['show'])
stand = np.fromfile(src/'stand.bin','<u2').reshape(-1,3)[37125:41250]*.7/65535-.35
shift = shape-stand
# Continue the two open upper-arm loops for the portrait crop. These rings
# belong only to the render mesh. FEM indices remain local to the solver.
from collections import Counter
quads = np.reshape(body['quads'],(-1,4))
counts = Counter(tuple(sorted(pair)) for q in quads for pair in zip(q,np.roll(q,-1)))
sleeves = []
for sign in (-1,1):
    edges = [(i,j) for q in quads for i,j in zip(q,np.roll(q,-1))
             if counts[tuple(sorted((i,j)))] == 1 and
             all(-.102 < base[k,1] < -.085 and sign*base[k,0] > .13 for k in (i,j))]
    # The chest opening passes through this height as well. Keep only
    # the connected component containing the outermost arm vertex.
    arm = {max((i for pair in edges for i in pair),key=lambda i: sign*base[i,0])}
    while True:
        more = {k for i,j in edges if i in arm or j in arm for k in (i,j)}
        if more <= arm: break
        arm.update(more)
    edges = [(i,j) for i,j in edges if i in arm]
    loop = sorted(arm)
    assert len(edges)==len(loop)==40
    start = base[loop]
    center = start.mean(0)
    prev = dict(zip(loop,loop))
    # depth, lateral shift, forward shift, horizontal and sagittal radii
    for depth,dx,dz,rx,rz in [
        (.012,.001,0,.99,.99),(.035,.004,.001,.96,.96),(.062,.007,.003,.90,.90),
        (.085,.010,.004,.84,.84),(.100,.012,.005,.82,.80),(.118,.014,.009,.84,.82),
        (.143,.016,.016,.89,.88),(.164,.018,.023,.86,.83),(.198,.022,.036,.77,.74),
        (.240,.027,.054,.65,.66),(.300,.033,.081,.53,.53)]:
        ring = center+[sign*dx,-depth,dz]+(start-center)*[rx,1,rz]
        new = dict(zip(loop,range(len(base),len(base)+len(loop))))
        sleeves.extend([prev[j],prev[i],new[i],new[j]] for i,j in edges)
        base = np.vstack([base,ring])
        prev = new
n = len(base)

def tris(q):
    return np.reshape(q,(-1,4))[:,[0,1,2,0,2,3]].reshape(-1,3)

def ring(faces):
    edges = {}
    for tri in faces:
        for a,b in zip(tri,tri[[1,2,0]]):
            k = min(a,b),max(a,b)
            if k in edges: del edges[k]
            else: edges[k] = a,b
    links = dict(edges.values())
    loops = []
    while links:
        v = next(iter(links))
        path = []
        while v in links:
            path.append(v)
            v = links.pop(v)
        loops.append(path)
    return max(loops,key=len)

grid = np.array([[i,i+1,i+76,i+75] for i in range(75*54) if i%75!=74])
inner = tris(grid[show[grid].min(1)>.97])+n
outer = tris(np.vstack([quads,sleeves]))
rest = np.vstack([base,shape])
a,b = ring(outer),ring(inner)
def area(r):
    x,y = rest[r,:2].T
    return x@np.roll(y,-1)-y@np.roll(x,-1)
if area(a)*area(b)>0: inner = inner[:,::-1]
else: b.reverse()
b = np.roll(b,-np.argmin(np.linalg.norm(rest[b]-rest[a[0]],axis=1))).tolist()
a.append(a[0])
b.append(b[0])
cost = np.sum((rest[a,None]-rest[b])**2,axis=2)
for i,j in np.ndindex(cost.shape):
    if i or j: cost[i,j] += min(cost[i-1,j] if i else np.inf,cost[i,j-1] if j else np.inf)
seam = []
while i or j:
    if not j or (i and cost[i-1,j]<cost[i,j-1]):
        seam.append([a[i],a[i-1],b[j]])
        i -= 1
    else:
        seam.append([a[i],b[j-1],b[j]])
        j -= 1
faces = np.vstack([outer,inner,seam])
links = []
for v,(u,w) in enumerate(uv):
    if u<0: continue
    i,j = min(int(u),73),min(int(w),53)
    k = 75*j+i
    p,q = u-i,w-j
    weights = np.array([(1-p)*(1-q),p*(1-q),(1-p)*q,p*q])
    blend = min(1,2*weights@show[[k,k+1,k+75,k+76]])
    if blend>0: links.append([v,k,p,q,blend])

def write(path,*arrays):
    with path.open('wb') as f:
        for ar in arrays:
            value = np.ascontiguousarray(ar)
            f.write(value.nbytes.to_bytes(4,'little'))
            value.tofile(f)

for size,folder in [('l',src),('m',src/'m'),('s',src/'s')]:
    for key in json.loads((folder/'moves/index.json').read_text('utf8')):
        file = folder/'moves'/key
        c = json.loads(file.with_suffix('.json').read_text('utf8'))
        frame = np.fromfile(file.with_suffix('.bin'),'<u2').reshape(c['frames'],c['nodes'],3)[0]*.7/65535-.35
        offset = np.zeros_like(frame)
        offset[:4125] = shift
        cloth,mpa = [],[]
        if 'quad' in c:
            for start in range(4125,c['back'][0],96):
                end = min(start+96,c['back'][0])
                d = np.sum((frame[start:end,None]-frame[:4125])**2,axis=2)
                near = np.argpartition(d,3,axis=1)[:,:4]
                w = 1/(1e-6+np.take_along_axis(d,near,axis=1))
                offset[start:end] = np.einsum('ij,ijk->ik',w/w.sum(1,keepdims=True),shift[near])
            cloth = tris(c['quad']).tolist()
            mpa = np.repeat(c['mpa'],2).tolist()
            follow = dict(c['chain'])
            paths = []
            for v in follow.keys():
                if v in follow.values(): continue
                path = [v]
                while path[-1] in follow: path.append(follow[path[-1]])
                paths.append(path)
            for k in range(1,len(paths)):
                if k==len(paths)//2: continue
                a,b = paths[k-1:k+1]
                i=j=0
                while i+1<len(a) or j+1<len(b):
                    tri = [a[i],b[j]]
                    if (i+1)*(len(b)-1)<=(j+1)*(len(a)-1):
                        i+=1
                        tri.append(a[i])
                    else:
                        j+=1
                        tri.append(b[j])
                    if len(set(tri))==3:
                        cloth.append(tri)
                        mpa.append(c['strap_mpa'])
        stats = [c['period'],c['sway'],c['root'],c.get('strap_kpa',0),c.get('tight',0),*np.mean(c['mm'],0)]
        write(dst/(size+'-'+key+'.mesh'),np.array(stats,'f'),np.array(c['chest'],'f'),
              offset.astype('f'),np.array(cloth,'i')+n,np.array(mpa,'f'))
# Launch.ps1 uses this file to detect a complete upgrade from the old torso.
write(dst/'portrait.mesh',base.astype('f'),faces.astype('i'),np.array(links,'f'))
print('Meshes',len(list(dst.glob('*.mesh'))))
