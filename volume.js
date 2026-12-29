// 走行データのうち、同じ型の隣り合う2サイズだけを補間する。
const anchors = {s:310, m:515, l:770};
export function interval(ml) {
  for (const [key,value] of Object.entries(anchors)) {
    if (ml === value) return {base:key, weight:0};
  }
  if (ml > anchors.l && ml <= 3000) return {base:'l', preview:ml, weight:0};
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

// 770 mL より上は形状の例示のみ。体表と衣服に同じ連続変形をかける。
// 胸郭からの距離に応じて広げ、肩・背面・腹部に向かって変形を消す。
export function previewSize(figure,ml) {
  const amount = Math.cbrt(ml/anchors.l)-1;
  function smooth(x) {
    const t = Math.max(0,Math.min(1,x));
    return t*t*(3-2*t);
  }
  function expand(points) {
    for (let i=0; i<points.length; i+=3) {
      const x=points[i], y=points[i+1], z=points[i+2];
      if (z<=.012 || y<-.15 || y>.15) continue;
      const height = 1-smooth((Math.abs(y)-.05)/.10);
      const distance = Math.hypot(x*.70,z);
      const influence = height*smooth((z-.012)/.07)*smooth((distance-.101)/.069);
      const factor = amount*influence;
      points[i] += factor*x*.42;
      points[i+1] += factor*(y*.54-.061);
      points[i+2] += factor*(.066+.94*Math.max(0,z-.09));
    }
  }
  return {
    c:figure.c, preview:ml,
    at(t,fix,move) {
      figure.at(t,fix,move);
      expand(figure.skin.array);
      if (figure.cloth) expand(figure.cloth.array);
    },
    render(studio) { figure.render(studio); }
  };
}

// 通常域は5 mL刻み。拡大域だけ刻みを広げてスライダーの精度を保つ。
export const volumeAt = tick => tick<=770 ? tick : 800+(tick-775)*10;
export const tickAt = ml => ml<=770 ? ml : 775+(ml-800)/10;

// cup_labels.py で求めたモデル固有の区切り。代表値には計算済みの3点を優先する。
// [カップ、最小目盛の体積、メニュー選択時の代表値]
export const cups = [
  ['AA',310,310], ['A',445,515], ['B',610,770], ['C',800,900],
  ['D',1000,1100], ['E',1250,1350], ['F',1500,1600], ['G',1750,1900],
  ['H',2100,2250], ['I',2400,2600], ['J',2800,3000]
];
export function cupAt(ml) {
  return cups.findLast(([,start]) => ml >= start)[0];
}
