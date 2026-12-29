// 走行データのうち、同じ型の隣り合う2サイズだけを補間する。
const anchors = {s:310, m:515, l:770};
export function interval(ml) {
  for (const [key,value] of Object.entries(anchors)) {
    if (ml === value) return {base:key, weight:0};
  }
  if (!(ml > anchors.s && ml < anchors.l)) throw new RangeError('範囲外の体積');
  const other = ml < anchors.m ? 's' : 'l';
  return {base:'m', other, weight:(ml-anchors.m)/(anchors[other]-anchors.m)};
}

// 普通のブラはカップの下をくり抜くため、帯の各行で残る頂点が異なる。
// model.Garment の並び順に従い、下から順に行を復元する。
function strips(c, start) {
  const row = new Map([[start,0]]);
  for (let i=0; i<c.quad.length; i+=4) {
    const [a,b,d,e] = c.quad.slice(i,i+4);
    if (a < start || Math.max(a,b,d,e) >= c.back[0]) continue;
    const y = row.get(a);
    row.set(b,y);
    row.set(d,y+1);
    row.set(e,y+1);
  }
  const runs = [];
  for (let i=start; i<c.back[0]; i++) {
    const y = row.get(i);
    if (!Number.isInteger(y)) throw new Error('帯の列を特定できません');
    (runs[y] ??= []).push(i);
  }
  return runs;
}

function correspondence(a,b,ns) {
  const n = a.cloth.count;
  const lo = new Uint32Array(n), hi = new Uint32Array(n), fraction = new Float32Array(n);
  function pair(v, left, right=left, w=0) {
    lo[v-ns] = (left-ns)*3;
    hi[v-ns] = (right-ns)*3;
    fraction[v-ns] = w;
  }
  function align(src,dst,skipEnds=false) {
    if (src.length !== dst.length) throw new Error('布の区画数が一致しません');
    src.forEach((line,k) => {
      const target = dst[k];
      line.forEach((v,i) => {
        if (skipEnds && (i===0 || i===line.length-1)) return;
        const x = i*(target.length-1)/Math.max(1,line.length-1);
        pair(v,target[Math.floor(x)],target[Math.ceil(x)],x-Math.floor(x));
      });
    });
  }
  const end = a.c.kind==='bra' ? ns + 2*15*15 : a.c.back[0];
  for (let i=ns; i<end; i++) pair(i,i);
  if (a.c.kind==='bra') {
    const rows = strips(a.c,end), other = strips(b.c,end);
    // 左右の脇と中央を個別に対応付け、カップを横切る補間を避ける。
    const partition = (lines,c) => {
      const edges = new Set();
      for (let i=0;i<c.quad.length;i+=4) {
        edges.add(c.quad[i]+'-'+c.quad[i+1]);
        edges.add(c.quad[i+3]+'-'+c.quad[i+2]);
      }
      return lines.map(line => {
        const groups = [];
        line.forEach((v,i) => {
          if (!i || !edges.has(line[i-1]+'-'+v)) groups.push([]);
          groups.at(-1).push(v);
        });
        return groups;
      });
    };
    const src = partition(rows,a.c), dst = partition(other,b.c);
    rows.forEach((line,i) => {
      const left = src[i], right = dst[i];
      if (left.length===right.length) align(left,right);
      else align([line],[other[i]]);
    });
  }
  a.c.back.forEach((v,i) => pair(v,b.c.back[i]));
  align(a.straps,b.straps,true);
  return (src,dst,w) => {
    for (let i=0; i<n; i++) for (let k=0; k<3; k++) {
      const x=dst[lo[i]+k], y=dst[hi[i]+k];
      src[3*i+k] += w*(x+(y-x)*fraction[i]-src[3*i+k]);
    }
  };
}

const mappings = new WeakMap();
export function interpolate(a,b,w,ns) {
  const c = {...a.c};
  const mix = (x,y) => x+(y-x)*w;
  if (c.quad) {
    for (const field of ['sway','root','strap_kpa','tight']) c[field] = mix(a.c[field],b.c[field]);
  } else {
    c.mm = c.mm.map((line,i) => line.map((x,k) => mix(x,b.c.mm[i][k])));
  }
  let blend;
  if (a.cloth) {
    if (!mappings.has(a)) mappings.set(a,new WeakMap());
    const pairs = mappings.get(a);
    if (!pairs.has(b)) pairs.set(b,correspondence(a,b,ns));
    blend = pairs.get(b);
  }
  return {
    c,
    at(t,fix,move) {
      a.at(t,fix,move);
      b.at(t,fix,move);
      const src=a.skin.array, dst=b.skin.array;
      for (let i=0; i<src.length; i++) src[i] = mix(src[i],dst[i]);
      if (blend) blend(a.cloth.array,b.cloth.array,w);
    },
    render(studio) { a.render(studio); }
  };
}
