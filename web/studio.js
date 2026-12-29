import * as THREE from 'three';

// 表示用の面だけを平滑化。布の外周は輪郭に沿って補間する。
export function finish(geometry, cloth) {
  const pos = geometry.attributes.position;
  const ring = Array.from({length: pos.count}, () => new Set());
  const border = new Map();
  const indices = geometry.index.array;
  for (let i = 0; i < indices.length; i++) {
    const a = indices[i], b = indices[i % 3 === 2 ? i - 2 : i + 1];
    ring[a].add(b);
    ring[b].add(a);
    const key = Math.min(a,b) * pos.count + Math.max(a,b);
    if (border.has(key)) border.delete(key);
    else border.set(key, [a,b]);
  }
  const rim = new Map();
  for (const [a,b] of border.values()) {
    for (const v of [a,b]) if (!rim.has(v)) rim.set(v, []);
    rim.get(a).push(b);
    rim.get(b).push(a);
  }
  if (cloth) {
    const binding = new Float32Array(pos.count).fill(1);
    for (const v of rim.keys()) binding[v] = 0;
    geometry.setAttribute('binding', new THREE.BufferAttribute(binding, 1));
  }
  const offsets = new Uint32Array(pos.count + 1), neighbors = [];
  ring.forEach((set, v) => {
    neighbors.push(...(rim.get(v) ?? set));
    offsets[v+1] = neighbors.length;
  });
  const temp = new Float32Array(pos.array.length);
  return () => {
    for (let pass = 0; pass < (cloth ? 2 : 4); pass++) {
      const src = pass % 2 ? temp : pos.array, out = pass % 2 ? pos.array : temp;
      for (let v = 0; v < pos.count; v++) {
        const start = offsets[v], end = offsets[v+1], n = end - start;
        for (let k = 0; k < 3; k++) {
          let sum = 0;
          for (let j = start; j < end; j++) sum += src[3*neighbors[j]+k];
          const i = 3*v+k;
          out[i] = n ? .52*src[i] + .48*sum/n : src[i];
        }
      }
    }
    geometry.computeVertexNormals();
  };
}

// 変形前の座標を使って肌の粒子と編み目を表面に固定する。
const grain = new Uint8Array(256*256);
let seed = 53;
for (let i = 0; i < grain.length; i++) {
  seed = (Math.imul(seed,1664525)+1013904223) >>> 0;
  grain[i] = seed >>> 24;
}
const noise = new THREE.DataTexture(grain,256,256,THREE.RedFormat);
noise.wrapS = noise.wrapT = THREE.RepeatWrapping;
noise.generateMipmaps = true;
noise.minFilter = THREE.LinearMipmapLinearFilter;
noise.magFilter = THREE.LinearFilter;
noise.needsUpdate = true;

function detail(shader, cloth, color, height) {
  shader.uniforms.grainMap = {value: noise};
  const vary = 'varying vec3 anchor; varying vec3 deformed; varying float edge;\n';
  shader.vertexShader = vary + 'attribute vec3 rest;\n' + (cloth ? 'attribute float binding;\n' : '') +
    shader.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\nanchor=rest; deformed=position; edge='+(cloth?'binding':'1.')+';');
  shader.fragmentShader = vary + `
    uniform sampler2D grainMap;
    float grain(vec2 coord) { return texture2D(grainMap,coord).r - .5; }
  ` + shader.fragmentShader.replace('#include <map_fragment>', '#include <map_fragment>\n'+color)
    .replace('#include <normal_fragment_maps>', `
      #include <normal_fragment_maps>
      ${height}
      vec3 dx = dFdx(-vViewPosition), dy = dFdy(-vViewPosition);
      vec3 rx = cross(dy,normal), ry = cross(normal,dx);
      float det = dot(dx,rx);
      vec3 slope = (rx*dFdx(relief) + ry*dFdy(relief))*sign(det)/max(abs(det),1e-10);
      normal = normalize(normal - slope / (1. + length(slope)));
    `);
}

export function skinMaterial() {
  const material = new THREE.MeshStandardMaterial({color:0xc9917c, roughness:.68, side:THREE.DoubleSide});
  material.onBeforeCompile = shader => {
    detail(shader,false,`
      vec2 st = anchor.xy + vec2(.54,-.38)*anchor.z;
      float pore = grain(st*5.6);
      float blush = grain(st*.19) + .5*grain(st*.65);
      float warm = smoothstep(.095,.16,anchor.y) + smoothstep(.15,.21,abs(anchor.x));
      diffuseColor.rgb *= 1. + .12*pore + .07*grain(st*1.75);
      diffuseColor.rgb *= vec3(1.03, .99, .97) + vec3(.045,.1,.12)*blush - warm*vec3(.005,.037,.038);
      float pit = length(vec3(abs(anchor.x)-.151,anchor.y-.05,anchor.z-.025));
      diffuseColor.rgb *= .72+.28*smoothstep(.015,.085,pit);
    `, 'float relief = .000105*pore + .00008*grain(st*2.);');
    shader.fragmentShader = shader.fragmentShader.replace('#include <opaque_fragment>', `
      float wrap = pow(1.-clamp(dot(normal,normalize(vViewPosition)),0.,1.),2.);
      outgoingLight += diffuseColor.rgb*vec3(.18,.10,.075)*(.35+wrap);
      #include <opaque_fragment>
    `);
  };
  material.customProgramCacheKey = () => 'skin';
  return material;
}

// シワは外観用。局所的な伸縮で強さを変え、帯や脇に寄せる。
export function knit(material) {
  const shift = material.onBeforeCompile;
  material.onBeforeCompile = shader => {
    shift(shader);
    detail(shader,true,`
      float band = 1. - smoothstep(-25., -24.6, vMapUv.y);
      float rib = sin(vMapUv.x * 9.) * (1. - smoothstep(.1, .6, fwidth(vMapUv.x)));
      float sideDist = abs(anchor.x);
      float sideFold = smoothstep(.07,.155,sideDist)*(1.-smoothstep(.03,.115,anchor.y));
      float lowFold = exp(-pow(abs(anchor.y+.054)*28.,2.));
      float localArea = length(cross(dFdx(deformed),dFdy(deformed)));
      float restArea = length(cross(dFdx(anchor),dFdy(anchor)));
      float slack = clamp(1.-localArea/max(1e-10,restArea),-.24,.36);
      float u = sideDist + anchor.z*.6, v = anchor.y;
      float wave = v*268. + sin(u*31.+v*16.)*2.2 + u*86. + sin(anchor.z*61.)*.76 + anchor.x*35.;
      float gather = smoothstep(-.7,.84,sin(79.*v+u*63.)+sin(92.*u-21.*v));
      float creases = sin(wave) + .22*sin(wave*1.79+u*70.);
      float amount = (.88+slack*1.65)*(.023+.66*sideFold+.31*lowFold)*(.19+.81*gather)*(1.-.91*band)*smoothstep(.1,.75,edge);
      diffuseColor.rgb *= 1. + .067*amount*creases;
      diffuseColor.rgb *= mix(1., .50 + .13 * rib, band);
      diffuseColor.rgb *= mix(.37, 1., smoothstep(.32,.44,edge));
      diffuseColor.rgb += .065 * (1. - smoothstep(.02,.085,abs(edge-.46)));
    `, `
      float relief = .00078*amount*creases + .00013*band*rib + .00042*(1.-smoothstep(.1,.58,edge));
    `);
  };
  material.customProgramCacheKey = () => 'knit';
  return material;
}

// 切断面を別メッシュにして、腕や腰の側面の法線を保つ。
export function endCaps(geometry, base) {
  const edges = new Map(), idx = geometry.index.array;
  for (let i = 0; i < idx.length; i++) {
    const a = idx[i], b = idx[i % 3 === 2 ? i - 2 : i + 1];
    const key = Math.min(a,b) * base.length + Math.max(a,b);
    if (edges.has(key)) edges.delete(key);
    else edges.set(key,[a,b]);
  }
  const next = new Map(edges.values()), faces = [];
  while (next.size) {
    const first = next.keys().next().value, loop = [];
    let v = first;
    while (next.has(v)) {
      loop.push(v);
      const w = next.get(v);
      next.delete(v);
      v = w;
    }
    if (v !== first || loop.some(i => base[i*3+1] > -.08)) continue;
    for (let j = 2; j < loop.length; j++) faces.push(first,loop[j],loop[j-1]);
  }
  return faces;
}

// 胴の開口部と計算格子の外周を一枚の面に縫い合わせる。
export function joinTorso(base, shape, outer, inner) {
  const offset = base.length/3, rest = new Float32Array([...base,...shape]);
  const core = inner.map(i => i+offset);
  function longestLoop(faces) {
    const edges = new Map();
    for (let i=0; i<faces.length; i++) {
      const a=faces[i], b=faces[i%3===2 ? i-2 : i+1];
      const key=Math.min(a,b)*rest.length+Math.max(a,b);
      if (edges.has(key)) edges.delete(key);
      else edges.set(key,[a,b]);
    }
    const next = new Map(edges.values());
    let longest=[];
    while(next.size) {
      const path=[];
      let v=next.keys().next().value;
      while(next.has(v)) {
        path.push(v);
        const w=next.get(v);
        next.delete(v);
        v=w;
      }
      if(path.length>longest.length) longest=path;
    }
    return longest;
  }
  const a=longestLoop(outer), b=longestLoop(core);
  const area = ring => ring.reduce((sum,i,k)=>{
    const j=ring[(k+1)%ring.length];
    return sum+rest[3*i]*rest[3*j+1]-rest[3*j]*rest[3*i+1];
  },0);
  if (area(a)*area(b)>0) core.reverse();
  else b.reverse();
  const distance = (i,j) => (rest[3*i]-rest[3*j])**2+(rest[3*i+1]-rest[3*j+1])**2+(rest[3*i+2]-rest[3*j+2])**2;
  const nearest = b.reduce((p,q)=>distance(a[0],p)<distance(a[0],q)?p:q);
  b.push(...b.splice(0,b.indexOf(nearest)));
  a.push(a[0]); b.push(b[0]);
  // 周回順を維持し、つなぎ目の辺の長さの二乗和を最小化する。
  const n=b.length, cost=new Float64Array(a.length*n);
  for(let i=0;i<a.length;i++) for(let j=0;j<n;j++) {
    const k=i*n+j;
    if(k) cost[k]=distance(a[i],b[j])+Math.min(i?cost[k-n]:Infinity,j?cost[k-1]:Infinity);
  }
  const faces=[...outer,...core];
  let i=a.length-1,j=n-1;
  while(i||j) {
    const k=i*n+j;
    if(!j || (i && cost[k-n]<cost[k-1])) {
      faces.push(a[i],a[i-1],b[j]);
      i--;
    } else {
      faces.push(a[i],b[j-1],b[j]);
      j--;
    }
  }
  return {faces,rest};
}

// 肩周辺だけを探索して、肩ひもを動く体表へ寄せる。
// 腕の外側に引かれないよう、肩の断面上で放射方向の距離を補正する。
export function fitShoulders(base, motion, paths, offset) {
  const samples = [[],[]];
  for (let i=0; i<base.length; i+=3) {
    if (base[i+1]>.064 && motion[i]<.48 && Math.abs(base[i])>.035)
      samples[Number(base[i]>0)].push(i);
  }
  const straps = paths.flatMap(path => path.slice(1,-1).map((v,i) =>
    [3*(v-offset),Math.min(1,(i+1)/4,(path.length-i-2)/4)]));
  return (body,cloth) => {
    for (const [i,blend] of straps) {
      const x=cloth[i], y=cloth[i+1]-.079, z=cloth[i+2]+.005;
      if(y<.006) continue;
      const r=Math.hypot(y,z), ny=y/r, nz=z/r;
      let weight=0, sum=0;
      for (const j of samples[Number(x>0)]) {
        const dx=body[j]-x;
        if(Math.abs(dx)>.024) continue;
        const sy=body[j+1]-.079, sz=body[j+2]+.005;
        const projection=sy*ny+sz*nz;
        if(projection<.035) continue;
        const tangent=sy*nz-sz*ny;
        const w=Math.max(0,1-(dx*dx+tangent*tangent)/.000576)**3;
        sum+=w*projection;
        weight+=w;
      }
      if(weight<.025) continue;
      const delta=THREE.MathUtils.clamp(sum/weight+.003-r,-.018,.009)*blend*THREE.MathUtils.smoothstep(y,.006,.041);
      cloth[i+1]+=ny*delta;
      cloth[i+2]+=nz*delta;
    }
  };
}
