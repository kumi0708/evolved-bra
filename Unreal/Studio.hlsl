// Studio lighting in camera space. Coord and Detail.x are undeformed metres.
if (Detail.y > 3.5) {
    float2 p = Coord;
    float2 d = float2(abs(p.x)-0.50,p.y-0.06);
    float glow = exp(-5.5*dot(d,d));
    float strip = exp(-120*pow(abs(abs(p.x)-.81),2))*.025;
    return float3(.008,.014,.027)+float3(.115,.175,.235)*glow+strip*float3(.4,.7,1);
}
float3 V = normalize(EyeDir);
float3 N = normalize(SurfaceN);
if (dot(N,V)<0) N=-N;
float3 K=normalize(float3(-.68,-.54,.78));
float3 R=normalize(float3(.34,.93,.44));
float key=saturate(dot(N,K)*.82+.18);
float edge=saturate(dot(N,R));
float rim=pow(1-saturate(dot(N,V)),3);
if (Detail.y>2.5) return Tint.rgb*(.47+.64*key);
// Object-space noise stays attached to the moving material. No screen-space grain.
struct FGrain {
    float hash(float2 a) {
        float3 b=frac(a.xyx*float3(.1031,.1030,.0973));
        b+=dot(b,b.yzx+33.33);
        return frac((b.x+b.y)*b.z);
    }
    float noise(float2 p) {
        float2 i=floor(p),f=frac(p);
        f=f*f*(3-2*f);
        return lerp(lerp(hash(i),hash(i+float2(1,0)),f.x),
                    lerp(hash(i+float2(0,1)),hash(i+1),f.x),f.y)-.5;
    }
};
FGrain grain;
float2 mm=(Coord+Detail.x*float2(.49,.32))*1000;
float footprint=max(length(ddx(mm)),length(ddy(mm)));
if(Detail.y>1.5 && Detail.y<1.96) {
    float occlusion=saturate((Detail.y-1.6)/.3);
    float pigment=grain.noise(mm*.043)+.48*grain.noise(mm*.145);
    float red=grain.noise(mm*.082+17);
    float micro=grain.noise(mm*1.54)*saturate(1.6-footprint);
    float pores=grain.noise(mm*3.5)*saturate(1.25-footprint*2);
    float2 grid=mm/7.0;
    float2 seed=floor(grid);
    float2 spot=frac(grid)-.18-.64*float2(grain.hash(seed),grain.hash(seed+9));
    float freckles=smoothstep(.81,.98,grain.hash(seed+42))*
        (1-smoothstep(.025,.085+footprint*.07,length(spot)));
    float3 skin=float3(.615,.294,.169)*(1+.106*pigment+.062*micro+.055*pores-.29*freckles);
    skin*=1+float3(.036,-.084,-.10)*red;
    // A broader diffuse lobe in red approximates light scattered below the surface.
    float ndl=dot(N,K);
    float3 wrap=float3(.54,.35,.28);
    float3 sun=saturate((ndl+wrap)/(1+wrap));
    float3 fill=float3(.22,.235,.29)+float3(.34,.45,.67)*edge;
    float3 diffuse=skin*(fill+float3(1.36,1.30,1.26)*sun);
    float gloss=saturate(dot(N,normalize(V+K)));
    float oil=(.055*pow(gloss,17)+.092*pow(gloss,83))*(1+.53*micro+.27*pores);
    float3 bounce=float3(.21,.085,.043)*pow(saturate(dot(N,normalize(float3(.25,-1,.3)))),4);
    float3 sheen=float3(.18,.24,.33)*pow(edge,5)+float3(.19,.16,.13)*rim;
    return (diffuse+oil+bounce+sheen)*(1-occlusion*float3(.46,.55,.59));
}
bool ceramic=Detail.y>1.96;
float3 base=Tint.rgb*(ceramic?.61:1.0);
float weave=0;
if (!ceramic) {
    float3 rest=float3(Coord,Detail.x);
    float2 uv=float2(rest.x+.61*rest.z,rest.y+.24*rest.z)*1000;
    float2 yarn=uv*float2(.51,.46);
    float2 aa=saturate(1.25-fwidth(yarn));
    weave=dot(aa,cos(yarn*6.28318+sin(yarn.yx*3.14159)*.65))*.10;
    // Yarn-scale roughness, alternating knit loops and larger tension ridges near seams.
    float fuzz=grain.noise(uv*1.6)*saturate(1.65-footprint);
    weave+=.25*fuzz+.09*grain.noise(uv*float2(.16,1.15));
    float bind=1-smoothstep(.29,.42,Detail.y);
    float piping=1-smoothstep(.025,.11,abs(Detail.y-.26));
    // Curved side panels and flatlock stitching in garment coordinates (mm).
    float x=abs(rest.x)*1000, y=rest.y*1000;
    float arc=x-123+0.0036*(y-12)*(y-12);
    float seamAA=max(.55,.55*fwidth(arc));
    float side=smoothstep(-seamAA,seamAA,arc);
    float flank=smoothstep(60,92,x);
    float seam=1-smoothstep(.55,.55+seamAA,abs(arc));
    float stitch=1-smoothstep(.24,.24+seamAA,abs(abs(arc)-2.7));
    float thread=.44+.56*smoothstep(-.35,.25,cos(y*1.42));
    float rib=1-smoothstep(-71,-69,y);
    float stripe=1-smoothstep(.34,1.18,abs(abs(y+75)-2.2));
    float vent=1-smoothstep(.14,.32,length(frac(uv*.21)-.5));
    base*=1-flank*(side*(.47+.22*vent)+.28*seam);
    float wrinkle=sin(arc*.82+2.6*sin(y*.092)+grain.noise(uv*.08));
    base*=1+.135*wrinkle*exp(-abs(arc)*.060)*flank;
    base+=flank*(.15*seam+.3*thread*stitch);
    base+=.27*stripe;
    // Three reflective chevrons printed along the centre line.
    float mark=abs(abs(y-14+.52*x)-5);
    float printMask=(1-smoothstep(.58,1.5,min(mark,abs(y-14+.52*x))))*(1-smoothstep(8,9,x));
    base=lerp(base,float3(.89,.94,1),printMask*smoothstep(.09,.114,rest.z));
    base*=1+weave-.56*bind-.42*rib+.10*rib*cos(uv.x*2.1);
    base+=piping*(.11+.15*smoothstep(-.6,.1,cos((uv.x+uv.y)*1.3)));
}
float3 light=float3(.12,.16,.24)+float3(1.45,1.32,1.21)*key+float3(.32,.62,.95)*edge;
float3 H=normalize(V+K);
float spec=pow(saturate(dot(N,H)),ceramic?42:15)*(ceramic?.215:.052);
if(!ceramic){
    float fiber=pow(saturate(1-abs(H.z-N.z*dot(N,H))),8);
    spec+=fiber*(.018+.13*rim)*(.8+weave);
    spec*=max(.1,1+2.25*weave);
}
float3 softbox=pow(edge,4)*float3(.33,.72,1.15)+rim*float3(.27,.44,.57);
float left=pow(saturate(dot(N,normalize(float3(.2,-1,.32)))),5);
return base*light+spec+softbox*(ceramic?.85:.55+weave)+left*float3(.52,.41,.34);
