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

// 縁取りとリブ編みの帯。変形前の高さを使い模様を布に固定する。
export function knit(material) {
  const shift = material.onBeforeCompile;
  material.onBeforeCompile = shader => {
    shift(shader);
    shader.vertexShader = 'attribute float binding; varying float edge;\n' + shader.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\nedge = binding;');
    shader.fragmentShader = 'varying float edge;\n' + shader.fragmentShader.replace('#include <map_fragment>', `
      #include <map_fragment>
      float band = 1. - smoothstep(-25., -24.6, vMapUv.y);
      float rib = sin(vMapUv.x * 9.) * (1. - smoothstep(.1, .6, fwidth(vMapUv.x)));
      diffuseColor.rgb *= mix(1., .50 + .13 * rib, band);
      diffuseColor.rgb *= mix(.37, 1., smoothstep(.32,.44,edge));
      diffuseColor.rgb += .08 * (1. - smoothstep(.02,.085,abs(edge-.46)));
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
