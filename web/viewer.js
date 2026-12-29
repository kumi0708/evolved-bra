import { interval, interpolate, previewSize, volumeAt, tickAt } from './volume.js';
// export.py が書き出した立体を、2つ並べて動かす
import { finish, knit, endCaps, skinMaterial, joinTorso, fitShoulders } from './studio.js';
import * as THREE from 'three';
import { OrbitControls } from './OrbitControls.js';
import { torso } from './torso.js';

const $ = s => document.querySelector(s), json = f => fetch(f).then(r => r.json());
const LO = -.35, SC = .7 / 65535, BG = '#0e1418';
const TYPES = [['none', 'ブラなし'], ['sports_standard', 'スポブラ Standard'], ['sports_evolved', 'スポブラ Evolved'], ['regular_standard', '普通のブラ Standard'], ['regular_evolved', '普通のブラ Evolved']];
const MOVES = [['walk', '歩く'], ['up', '階段を上る'], ['down', '階段を下りる'], ['jog', 'ゆっくり走る'], ['run', '走る'], ['fast', '速く走る'], ['quick', '小刻みに走る'], ['jump', 'ジャンプ'], ['cut', '横へ切り返す'], ['bend', '前かがみで歩く']];
// 生地の硬さ [MPa] と色
const FABRIC = [[.3, '#8fdcf2', '0.3 以下'], [.9, '#55b7bd', '0.3〜0.9'], [1.45, '#a9c95c', '0.9〜1.45'], [2, '#f0bd45', '1.45〜2'], [2.8, '#f58b45', '2〜2.8'], [99, '#ff5f4d', '2.8 以上']];
const color = v => FABRIC.find(f => v <= f[0])[1];

const [info, raw, stand, index] = await Promise.all([json('data/info.json'), json('data/body.json'), fetch('data/stand.bin').then(r => r.arrayBuffer()).then(b => new Uint16Array(b)), json('data/moves/index.json')]);
const { nx, ny, off } = info, NS = nx * ny, body = torso(raw, nx, ny);
$('#scale').innerHTML = '生地の硬さ MPa' + FABRIC.map(f => `<span><i style="background:${f[1]}"></i>${f[2]}</span>`).join('');

const grid = [];
for (let j = 0; j < ny - 1; j++) for (let i = 0; i < nx - 1; i++) { const a = j * nx + i; grid.push(a, a + 1, a + nx + 1, a + nx); }
const tris = q => { const o = []; for (let e = 0; e < q.length; e += 4) o.push(q[e], q[e + 1], q[e + 2], q[e], q[e + 2], q[e + 3]); return o; };
const edges = q => {
  const seen = new Set(), o = [];
  for (let e = 0; e < q.length; e += 4) for (let k = 0; k < 4; k++) {
    const a = q[e + k], b = q[e + (k + 1) % 4], key = Math.min(a, b) * 1e6 + Math.max(a, b);
    if (!seen.has(key)) { seen.add(key); o.push(a, b); }
  }
  return o;
};
// 計算範囲の端を、見た目のため人の形へ寄せる量
const morph = Float32Array.from(body.shape, (v, i) => v - LO - SC * stand[off * 3 + i]);
const isArm = v => body.move[v * 3] > .5;
const solid = [], joint = [];
for (let i = 0; i < body.quads.length; i += 4) {
  const q = body.quads.slice(i, i + 4);
  if (q.some(isArm)) continue;                               // 振れる腕は線だけ。布の横が見えるように
  if (q.some(v => body.move[v * 3] > .02) && q.some(v => body.tone[v] < .75)) { joint.push(...q); continue; }      // 肩の付け根は、奥を隠すだけの面
  if (q.every(v => body.tone[v] > .6)) solid.push(...q);
}
const skinF = grid.filter((_, i) => { const e = i - i % 4; return [0, 1, 2, 3].some(k => body.show[grid[e + k]] > .02); });

// 走りに合わせた肩・腕・骨盤の動き（見た目だけ）。角度は度、どれも片側の振れ幅
const GAIT = { arm: 34.4, armBack: 12, armOpen: 12, armIn: 6, armLag: 38, girdle: .006, girdleLag: 14, lift: .007, pelYaw: 5, pelRoll: 6.5, pelPitch: 3.1 };
const SWING = { walk: [.5, .5], up: [.4, .8], down: [.35, .7], jog: [.9, 1], run: [1, 1], fast: [1.15, 1.1], quick: [1, 1], jump: [.55, 0], cut: [.8, .8], bend: [.4, .5] };
const rad = Math.PI / 180, JOINT = [.164, .113, 0], LUMBAR = new THREE.Vector3(0, -.30, -.05), ONE = new THREE.Quaternion();
const turn = (x, y, z) => { const v = new THREE.Vector3(x, y, z).multiplyScalar(rad), l = v.length(); return new THREE.Quaternion().setFromAxisAngle(l ? v.divideScalar(l) : v.set(1, 0, 0), l); };
function gait(t, chest, move) {
  const w = 2 * Math.PI * t, m = Math.PI * .265 / .72, [ka, kp] = SWING[move], arm = GAIT.arm * ka;
  if (move === 'jump') { const c = Math.cos(2 * (w - 2 * Math.PI * .136) + .6), a = (arm * c + GAIT.armBack) * rad; return { pel: ONE, side: [-1, 1].map(s => ({ a, b: s * GAIT.armOpen * rad, dy: 0, dz: 0 })) }; }
  const pel = chest.clone().invert().multiply(turn(GAIT.pelPitch * kp * Math.cos(2 * (w - m)), -GAIT.pelYaw * kp * Math.cos(w), GAIT.pelRoll * kp * Math.cos(w - m)));
  return { pel, side: [-1, 1].map(s => {
    const c = -s * Math.cos(w - GAIT.armLag * rad), d = -s * Math.cos(w - GAIT.girdleLag * rad);
    return { a: -(arm * c - GAIT.armBack) * rad, b: s * (GAIT.armOpen - GAIT.armIn * c) * rad, dz: GAIT.girdle * d, dy: GAIT.lift * (1 - c) / 2 };
  }) };
}
const v3 = new THREE.Vector3(), q4 = new THREE.Quaternion();
function posed(out, base, W, g) {
  for (let i = 0; i < base.length; i += 3) {
    let x = base[i], y = base[i + 1], z = base[i + 2];
    const wa = W[i], ws = W[i + 1], wp = W[i + 2];
    if (ws || wa) {
      const s = g.side[x > 0 ? 1 : 0];
      if (wa) {
        let c = Math.cos(s.a * wa), n = Math.sin(s.a * wa), u = y - JOINT[1], v = z - JOINT[2]; y = JOINT[1] + u * c - v * n; z = JOINT[2] + u * n + v * c;
        const j = x > 0 ? JOINT[0] : -JOINT[0]; c = Math.cos(s.b * wa); n = Math.sin(s.b * wa); u = x - j; v = y - JOINT[1]; x = j + u * c - v * n; y = JOINT[1] + u * n + v * c;
      }
      y += s.dy * ws; z += s.dz * ws;
    }
    if (wp) { v3.set(x, y, z).sub(LUMBAR).applyQuaternion(q4.copy(ONE).slerp(g.pel, wp)).add(LUMBAR); x = v3.x; y = v3.y; z = v3.z; }
    out[i] = x; out[i + 1] = y; out[i + 2] = z;
  }
}

const face = o => new THREE.MeshBasicMaterial({ side: 2, polygonOffset: true, polygonOffsetFactor: 2, polygonOffsetUnits: 3000, ...o });
const line = o => new THREE.LineBasicMaterial({ transparent: true, ...o });
const toned = (hex, tone) => { const c = new THREE.Color(hex).toArray(); return new THREE.Float32BufferAttribute(tone.flatMap(t => [...c, t]), 4); };
// 奥行きだけ手前にして描く（画面での位置は変わらない）。布が、体の面に数 mm 入っても欠けないように
const shift = (m, k) => { m.onBeforeCompile = s => { s.vertexShader = s.vertexShader.replace('#include <project_vertex>', `#include <project_vertex>\nmvPosition.xyz *= 1. - (${k.toFixed(3)}) / length(mvPosition.xyz); gl_Position = projectionMatrix * mvPosition;`); }; m.customProgramCacheKey = () => String(k); return m; }, nearer = m => shift(m, .035);

// 点数の異なる肩ひもの列も、長さ方向の比率でつなぐ
function strapFaces(paths) {
  const faces = [];
  for (let k = 1; k < paths.length; k++) {
    if (k === paths.length / 2) continue;
    const a = paths[k - 1], b = paths[k];
    let i = 0, j = 0;
    while (i + 1 < a.length || j + 1 < b.length) {
      const left = a[i], right = b[j];
      const next = (i + 1) * (b.length - 1) <= (j + 1) * (a.length - 1) ? a[++i] : b[++j];
      // 背面では複数の列が同じ固定点に集まる。面積ゼロの面は縁判定を壊す。
      if (left !== right && next !== left && next !== right) faces.push(left, right, next);
    }
  }
  return faces.map(v => v - NS);
}

// 織り目を固定したまま生地と一緒に伸縮させる
const weave = new THREE.DataTexture(new Uint8Array([
  255,255,255,255, 175,175,175,255,
  175,175,175,255, 255,255,255,255
]), 2, 2);
weave.wrapS = weave.wrapT = THREE.RepeatWrapping;
weave.generateMipmaps = true;
weave.minFilter = THREE.LinearMipmapLinearFilter;
weave.magFilter = THREE.LinearFilter;
weave.needsUpdate = true;

const inner = [];
for (let i=0; i<skinF.length; i+=4) {
  const quad = skinF.slice(i,i+4);
  if (quad.every(v => body.show[v] > .97)) inner.push(...quad);
}
const joined = joinTorso(body.base, body.shape, tris(body.quads), tris(inner));

class Figure {
  constructor(c, d, name) {
    this.c = c; this.d = d;
    this.scene = new THREE.Scene(); this.fog = new THREE.Fog(BG, 1.05, 1.75);
    this.g = new THREE.Group(); this.scene.add(this.g);
    const attr = n => new THREE.BufferAttribute(new Float32Array(n * 3), 3);
    const add = (kind, pos, idx, mat, col) => { const g = new THREE.BufferGeometry().setAttribute('position', pos); g.setIndex(idx); if (col) g.setAttribute('color', col); const o = new kind(g, mat); o.frustumCulled = false; this.g.add(o); return o; };
    this.skin = attr(NS); this.body = attr(body.n);
    add(THREE.Mesh, this.skin, tris(skinF), face({ color: BG }));
    add(THREE.LineSegments, this.skin, edges(skinF), line({ color: '#cfdbe4', opacity: c.quad ? .22 : .55 }));
    add(THREE.Mesh, this.body, tris(solid), face({ color: BG }));
    add(THREE.Mesh, this.body, tris(joint.filter((_, i) => joint.slice(i - i % 4, i - i % 4 + 4).every(v => body.tone[v] > .1))), shift(face({ colorWrite: false }), -.05));
    add(THREE.LineSegments, this.body, body.lines, line({ vertexColors: true, depthWrite: false }), toned('#33404b', body.tone));
    this.surfaces = [];
    this.scene.add(new THREE.HemisphereLight(0xfff5ef, 0xd8b3ad, 1.05));
    for (const [x,y,z,power,tint] of [[-3,4,2,2.35,0xfff4ee],[3,1,-3,2.6,0xc9e2ff],[-2,1,-3,1.7,0xffdfc3],[2,1,3,.64,0xe4efff]]) {
      const lamp = new THREE.DirectionalLight(tint, power);
      lamp.position.set(x,y,z);
      if (x === -3) {
        lamp.castShadow = true;
        Object.assign(lamp.shadow.camera, {left:-.36,right:.36,top:.36,bottom:-.36,near:4,far:7});
        lamp.shadow.camera.updateProjectionMatrix();
        lamp.shadow.mapSize.set(1024,1024);
        lamp.shadow.normalBias = .002;
        lamp.shadow.bias = -.0003;
        lamp.shadow.radius = 3;
        lamp.shadow.intensity = .56;
      }
      this.scene.add(lamp);
    }
    const surface = (pos, idx, mat) => this.surfaces.push(add(THREE.Mesh, pos, idx, mat));
    const porcelain = new THREE.MeshStandardMaterial({color: 0x454854, roughness: .68, side: THREE.DoubleSide});
    const skin = c.quad ? skinMaterial() : porcelain;
    this.joined = attr(body.n+NS);
    surface(this.joined, joined.faces, skin);
    this.surfaces[0].receiveShadow = true;
    this.surfaces[0].castShadow = true;
    this.surfaces[0].geometry.setAttribute('rest', new THREE.Float32BufferAttribute(joined.rest,3));
    this.caps = add(THREE.Mesh, this.joined, endCaps(this.surfaces[0].geometry, body.base), porcelain);
    this.surfaces.push(this.caps);
    if (!c.quad) return;
    this.cloth = attr(c.nodes - NS);
    const next = new Map(c.chain), ends = new Set(c.chain.map(e => e[1]));
    this.straps = c.chain.filter(e => !ends.has(e[0])).map(([v]) => { const p = [v]; while (next.has(p.at(-1))) p.push(next.get(p.at(-1))); return p; });
    this.fit();
    this.drape = fitShoulders(body.base, body.move, this.straps, NS);
    const fabric = knit(nearer(new THREE.MeshPhysicalMaterial({
      color: name.includes('evolved') ? 0x00c4a7 : 0x9271f7,
      map: weave, sheen: .38, sheenColor: 0x9995af, roughness: .69, side: THREE.DoubleSide
    })));
    surface(this.cloth, [...tris(c.quad.map(v => v - NS)), ...strapFaces(this.straps)], fabric);
    this.surfaces.at(-1).castShadow = true;
    this.surfaces.at(-1).receiveShadow = true;
    const uv = [], rest = [];
    for (let v = NS; v < c.nodes; v++) {
      rest.push(this.at0(v,0), this.at0(v,1), this.at0(v,2));
      uv.push(Math.atan2(this.at0(v,0),this.at0(v,2)) * 45, this.at0(v,1) * 330);
    }
    this.surfaces.at(-1).geometry.setAttribute('rest', new THREE.Float32BufferAttribute(rest,3));
    this.surfaces.at(-1).geometry.setAttribute('uv', new THREE.Float32BufferAttribute(uv,2));
    const group = {};
    c.mpa.forEach((v, e) => (group[color(v)] ??= []).push(...c.quad.slice(e * 4, e * 4 + 4).map(i => i - NS)));
    for (const [k, q] of Object.entries(group)) {
      add(THREE.Mesh, this.cloth, tris(q), nearer(face({ color: k, transparent: true, opacity: .5, polygonOffsetFactor: 1, polygonOffsetUnits: 1 })));
      add(THREE.LineSegments, this.cloth, edges(q), nearer(line({ color: k, opacity: .75 })));
    }
    // 肩の上より後ろのひもは薄く
    const front = [], rear = [];
    for (const p of this.straps) { const y = p.map(v => this.at0(v, 1)), top = y.indexOf(Math.max(...y)); for (let i = 1; i < p.length; i++) (i <= top ? front : rear).push(p[i - 1] - NS, p[i] - NS); }
    add(THREE.LineSegments, this.cloth, rear, nearer(line({ color: color(c.strap_mpa), opacity: .32 })));
    add(THREE.LineSegments, this.cloth, front, nearer(line({ color: color(c.strap_mpa), opacity: .8 })));
  }
  dispose() {
    this.g.children.forEach(mesh => {
      mesh.geometry.dispose();
      mesh.material.dispose();
    });
    this.scene.children.forEach(light => light.shadow?.dispose());
  }
  render(studio) {
    this.scene.fog = studio ? null : this.fog;
    for (const mesh of this.g.children) mesh.visible = this.surfaces.includes(mesh) === studio;
    if (studio) {
      const dst = this.body.array, src = this.skin.array;
      // 頭部が省略されたモデルの首の切り口を整える
      for (let i = 1; i < dst.length; i += 3) {
        if (dst[i] <= .205) continue;
        const scale = Math.max(0, 1 - (dst[i] - .205) / .025);
        dst[i - 1] *= scale;
        dst[i + 1] *= scale;
        dst[i] = .205;
      }
      for (const [v,a,b,c,d,u,w,x,y] of body.link) {
        // 計算領域の端では腕・肩のポーズを保ち、中央だけ格子に追従させる。
        const weight = Math.min(1, 2*(u*body.show[a]+w*body.show[b]+x*body.show[c]+y*body.show[d]));
        for (let k = 0; k < 3; k++) {
          const point = u*src[3*a+k]+w*src[3*b+k]+x*src[3*c+k]+y*src[3*d+k];
          dst[3*v+k] += weight*(point-dst[3*v+k]);
        }
      }
      this.joined.array.set(dst);
      this.joined.array.set(src,dst.length);
      this.joined.needsUpdate = true;
      this.filters ??= this.surfaces.filter(m => m !== this.caps).map(m => finish(m.geometry, m.geometry.attributes.position === this.cloth));
      this.filters[0]();
      if (this.cloth) {
        this.drape(this.joined.array,this.cloth.array);
        this.filters[1]();
      }
      this.caps.geometry.computeVertexNormals();
    }
    renderer.render(this.scene, cam);
  }
  at0(v, k) { return LO + SC * this.d[v * 3 + k]; }
  // 皮膚の見た目の寄せに布もついて行く。背中の布は、見た目の背中の面のすぐ外まで出す
  fit() {
    const { c } = this, n = c.nodes - NS, M = this.shift = new Float32Array(n * 3);
    const cols = c.columns, col = new Map(c.back.map((v, i) => [v - NS, i % cols])), first = c.back[0] - NS, ease = u => { u = Math.min(Math.max(u, 0), 1); return u * u * (3 - 2 * u); };
    for (let v = 0; v < n; v++) {
      const p = [0, 1, 2].map(k => this.at0(v + NS, k)), near = [];
      for (let i = 0; i < NS; i++) { const e = [0, 1, 2].reduce((s, k) => s + (p[k] - this.at0(i, k)) ** 2, 0); if (near.length < 4 || e < near[3][0]) { near.push([e, i]); near.sort((a, b) => a[0] - b[0]); near.length = Math.min(near.length, 4); } }
      let s = 0; for (const [e, i] of near) { const w = 1 / (e + 1e-6); s += w; for (let k = 0; k < 3; k++) M[v * 3 + k] += w * morph[i * 3 + k]; }
      for (let k = 0; k < 3; k++) M[v * 3 + k] /= s;
      const h = Math.hypot(p[0], p[2]), low = .004 * Math.min(Math.max((-.06 - p[1]) / .03, 0), 1);
      M[v * 3] += p[0] / h * low; M[v * 3 + 2] += p[2] / h * low;      // 下の帯が皮膚の線に埋もれないように
      if (v < first) continue;
      const t = Math.atan2(p[0], p[2]), j = col.get(v), u = ease(j === undefined ? (Math.abs(t) - 1.5) / .35 : (Math.min(j, cols - 1 - j) + 1) / 5);
      const o = p[1] < .118 ? Math.max(body.back(p[1], t < 0 ? t + 2 * Math.PI : t) + .004 - h, 0) : 0;
      [p[0] / h, 0, p[2] / h].forEach((e, k) => { M[v * 3 + k] = M[v * 3 + k] * (1 - u) + o * e * u; });
    }
    // 肩ひもは計算した点のまま描き、両端の6点だけ、付いている布の寄せになじませる
    for (const p of this.straps) for (let i = 1, L = p.length - 1; i < L; i++) for (let k = 0; k < 3; k++)
      M[(p[i] - NS) * 3 + k] = M[(p[0] - NS) * 3 + k] * Math.max(1 - i / 6, 0) + M[(p[L] - NS) * 3 + k] * Math.max(1 - (L - i) / 6, 0);
  }
  at(t, fix, move) {
    const { c, d } = this, N = c.frames, f = (t * N - 1 + N) % N, a = Math.floor(f), w = f - a, b = (a + 1) % N, n = c.nodes * 3;
    const fill = (attr, o, add) => { const A = attr.array, p = a * n + o * 3, q = b * n + o * 3; for (let i = 0; i < A.length; i++) A[i] = LO + SC * (d[p + i] * (1 - w) + d[q + i] * w) + add[i]; attr.needsUpdate = true; };
    fill(this.skin, 0, morph); if (this.cloth) fill(this.cloth, NS, this.shift);
    const P = c.chest[a], Q = c.chest[b], q = new THREE.Quaternion(...P.slice(3)).slerp(new THREE.Quaternion(...Q.slice(3)), w);
    posed(this.body.array, body.base, body.move, gait(t, q, move)); this.body.needsUpdate = true;
    if (fix) { this.g.position.set(0, 0, 0); this.g.quaternion.identity(); } else { this.g.position.set(...[0, 1, 2].map(k => P[k] * (1 - w) + Q[k] * w)); this.g.quaternion.copy(q); }
  }
}

const renderer = new THREE.WebGLRenderer({ canvas: $('#gl'), antialias: true, alpha: true });
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFShadowMap;
renderer.setPixelRatio(Math.min(devicePixelRatio, 2)); renderer.setClearColor(BG, 0); renderer.setScissorTest(true);
const cam = new THREE.PerspectiveCamera(28, 1, .05, 10); cam.position.set(-.57, .09, 1.12);
const orbit = new OrbitControls(cam, $('#gl')); orbit.enablePan = false; orbit.minDistance = .5; orbit.maxDistance = 3; orbit.target.set(0, .012, .02);

$('#angle').onchange = e => {
  const a = +e.target.value * rad, distance = orbit.getDistance();
  cam.position.set(Math.sin(a), .06, Math.cos(a)).setLength(distance).add(orbit.target);
  orbit.update();
};
$('#view').onchange = () => document.body.classList.toggle('analysis', !!$('#view').selectedIndex);

// 大は既存データをそのまま使用。小・中は同じ型を別の体で計算したもの。
const directories = {l:'data/moves', m:'data/m/moves', s:'data/s/moves'};
const catalogs = {l:Promise.resolve(index)}, cache = new Map();
function catalog(size) {
  return catalogs[size] ??= json(`${directories[size]}/index.json`).catch(error => {
    delete catalogs[size];
    throw error;
  });
}
function load(size, name) {
  const key = `${directories[size]}/${name}`;
  if (cache.has(key)) {
    const found = cache.get(key);
    cache.delete(key);
    cache.set(key,found);
  } else {
    const data = Promise.all([json(key+'.json'),fetch(key+'.bin').then(r => r.arrayBuffer())]);
    cache.set(key, data.then(([c,b]) => {
      if (b.byteLength !== 6*c.frames*c.nodes) throw new Error(key);
      return new Figure(c,new Uint16Array(b),name);
    }).catch(error => {
      cache.delete(key);
      throw error;
    }));
  }
  return cache.get(key);
}
const types = [...new Set(index.map(n => n.split('-')[0]))], names = Object.fromEntries(TYPES), order = TYPES.map(t => t[0]);
types.sort((a, b) => (order.indexOf(a) + 99) % 99 - (order.indexOf(b) + 99) % 99);
const sizes = [...document.querySelectorAll('.size')];
const ranges = [...document.querySelectorAll('.volume-range')];
const picks = [...document.querySelectorAll('.design')], move = $('#move'), show = [null, null];
picks.forEach((s, i) => { s.append(...types.map(t => new Option(names[t] ?? t, t))); s.value = [['sports_standard', 'sports_evolved'][i], types[i], types[0]].find(t => types.includes(t)); s.onchange = refresh; });
const pct = v => (v > 0 ? '−' : '+') + Math.abs(v).toFixed(0) + '%';
let revision = 0;
async function refresh() {
  const request = ++revision;
  const selected = ranges.map(r => interval(volumeAt(+r.value)));
  const old = move.value;
  const status = [...document.querySelectorAll('output')];
  document.body.dataset.ready = '0';
  show.fill(null);
  document.querySelectorAll('#panes table').forEach(table => table.replaceChildren());
  status.forEach(o => o.textContent = '読み込み中…');
  try {
    const lists = await Promise.all(selected.map(async ({base,other}) => {
      const first = await catalog(base);
      if (!other) return first;
      const second = await catalog(other);
      return first.filter(key => key.endsWith('-run') && second.includes(key));
    }));
    if (request !== revision) return;
    const both = MOVES.filter(([m]) => picks.every((p,i) => lists[i].includes(`${p.value}-${m}`)));
    move.replaceChildren(...both.map(m => new Option(m[1], m[0])));
    move.value = both.some(m => m[0] === old) ? old : both.some(m => m[0] === 'run') ? 'run' : both[0]?.[0] ?? '';
    const next = await Promise.all(picks.map(async (p,i) => {
      if (!both.length) return null;
      const {base,other,weight,preview} = selected[i];
      const name = `${p.value}-${move.value}`;
      if (preview) return previewSize(await load(base,name),preview);
      if (!other) return load(base,name);
      const [a,b] = await Promise.all([load(base,name),load(other,name)]);
      return interpolate(a,b,weight,NS);
    }));
    if (request !== revision) return;
    show.splice(0,2,...next);
    // 表示中の2体と直近の2体だけ保持し、運動を切り替えたときのGPUメモリを抑える。
    while (cache.size > 4) {
      const [key, data] = cache.entries().next().value;
      cache.delete(key);
      data.then(figure => figure.dispose(), () => {});
    }
    status.forEach(o => o.textContent = '');
  } catch (error) {
    if (request !== revision) return;
    console.error(error);
    status.forEach(o => o.textContent = '読み込み失敗・選び直してください');
    return;
  }
  picks.forEach((p,i) => {
    const section = p.closest('section');
    section.dataset.type = p.value;
    const c = show[i]?.c, row = (a, b) => `<tr><td>${a}</td><td>${b}</td></tr>`;
    section.querySelector('table').innerHTML = !c ? row('この2つに共通の運動がありません', '') : show[i].preview ? row('拡大プレビュー', '形状のみ') : c.quad ? row('先端の揺れ', pct(c.sway)) + row('付け根の負荷', pct(c.root)) + row('肩の圧力', c.strap_kpa.toFixed(1) + ' kPa') + row('きつさ', c.tight.toFixed(2))
      : row('先端の揺れ（左右・上下・前後）', [0, 1, 2].map(k => ((c.mm[0][k] + c.mm[1][k]) / 2).toFixed(0)).join('・') + ' mm');
  });
  document.body.dataset.ready = '1';
}
ranges.forEach((range,i) => {
  const preset = sizes[i];
  const note = range.nextElementSibling;
  const presets = {s:310,m:515,l:770};
  let group;
  for (let ml=310; ml<=770; ml+=5) {
    if (Object.values(presets).includes(ml)) continue;
    const label = '推定 · '+Math.floor(ml/100)*100+' mL 台';
    if (group?.label !== label) {
      group = document.createElement('optgroup');
      group.label = label;
      preset.append(group);
    }
    group.append(new Option(ml+' mL',ml));
  }
  const large = document.createElement('optgroup');
  large.label = '拡大プレビュー（形状のみ）';
  for (let ml=800; ml<=3000; ml+=50) large.append(new Option(ml+' mL',ml));
  preset.firstElementChild.after(large);
  function update(reload=true) {
    const ml = volumeAt(+range.value);
    const {base,other,preview} = interval(ml);
    preset.value = other || preview ? String(ml) : base;
    range.setAttribute('aria-valuetext', ml+' mL');
    note.textContent = preview ? '拡大' : other ? '推定' : '計算値';
    note.parentElement.classList.toggle('estimated',!!(other || preview));
    if (reload) refresh();
  }
  const initial = Number(new URLSearchParams(location.search).get('preview'));
  if (i===1 && initial>=800 && initial<=3000 && initial%50===0) {
    range.value = tickAt(initial);
    picks[0].value = picks[1].value;
  }
  update(false);
  range.oninput = () => update();
  preset.onchange = () => {
    range.value = tickAt(presets[preset.value] ?? +preset.value);
    update();
  };
});
move.onchange = refresh; await refresh();

let t = 0, last = performance.now(), playing = true;
const play = $('#play'), phase = $('#phase');
function playback(on) {
  playing = on;
  play.textContent = on ? 'Ⅱ' : '▶';
  play.setAttribute('aria-label', on ? '一時停止' : '再生');
}
play.onclick = () => playback(!playing);
phase.oninput = () => { playback(false); t = +phase.value / 1000; };
renderer.setAnimationLoop(now => {
  const W = innerWidth, H = $('#gl').clientHeight, c = show[0]?.c ?? show[1]?.c;
  if (playing) t = (t + Math.min((now - last) / 1000, .1) * +$('#speed').value / (c?.period ?? 1)) % 1;
  last = now;
  if (playing) phase.value = t * 1000;
  if (renderer.domElement.width !== Math.round(W * renderer.getPixelRatio()) || renderer.domElement.height !== Math.round(H * renderer.getPixelRatio())) renderer.setSize(W, H, false);
  const stacked = matchMedia('(max-width: 600px) and (orientation: portrait)').matches;
  const width = stacked ? W - 108 : W / 2, height = stacked ? H / 2 : H;
  orbit.update();
  cam.aspect = width / height;
  // ジャンプは上下移動が約32 cm。胴固定のときだけ通常の倍率に戻す。
  const largest = Math.max(...show.map(f => f?.preview ?? 770));
  const zoom = 1 + .27*(largest-770)/2230;
  const framing = move.value === 'jump' && !$('#fix').checked ? 1.5 : 1;
  cam.fov = 2 * Math.atan(Math.tan(14 * rad) * zoom * Math.max(framing, .8 / cam.aspect)) / rad;
  // 操作欄の下に肩が収まるよう、各パネルの上に余白を取る。
  cam.setViewOffset(width, height, 0, -Math.min(32,height*.095), width, height);
  show.forEach((f, i) => {
    const x = stacked ? 0 : i * width, y = stacked ? (1-i) * height : 0;
    renderer.setViewport(x, y, width, height);
    renderer.setScissor(x, y, width, height);
    if (f) { f.at(t, $('#fix').checked, move.value); f.render(!$('#view').selectedIndex); } else renderer.clear();
  });
});

// 原著者の公開値と、選択した1運動の結果は別々に表示する。
const paper = $('#paper');
$('#about').onclick = async () => {
  paper.showModal();
  if ($('#summary table')) return;
  try {
    const source = await json('data/six_moves.json');
    const columns = TYPES.slice(1).map(([key]) => source[key]);
    function report(target, rows) {
      const head = ['スポ標準','スポ探索','普通標準','普通探索'];
      const body = rows.map(([title,format]) =>
        `<tr><th scope="row">${title}</th>${columns.map(c => `<td>${format(c)}</td>`).join('')}</tr>`);
      $(target).innerHTML = `<table><thead><tr><th></th>${head.map(h => `<th scope="col">${h}</th>`).join('')}</tr></thead><tbody>${body.join('')}</tbody></table>`;
    }
    report('#summary', [
      ['揺れの減少', c => c.sway.toFixed(1)+'%'],
      ['負荷の減少', c => c.root.toFixed(1)+'%'],
      ['きつさ', c => c.tight.toFixed(2)],
      ['肩 (kPa)', c => c.strap_kpa.toFixed(1)]
    ]);
    report('#motions', MOVES.filter(([m]) => columns.every(c => c.moves[m]))
      .map(([m,label]) => [label,c => Math.round(c.moves[m].sway)+'%']));
  } catch (error) {
    $('#summary').textContent = '結果を読み込めませんでした。';
    console.error(error);
  }
};
