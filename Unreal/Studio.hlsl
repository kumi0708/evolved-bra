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
bool ceramic=Detail.y>1.5;
float3 base=Tint.rgb*(ceramic?.61:1.0);
float weave=0;
if (!ceramic) {
    float3 rest=float3(Coord,Detail.x);
    float2 uv=float2(rest.x+.61*rest.z,rest.y+.24*rest.z)*1000;
    float2 yarn=uv*float2(.51,.46);
    float2 aa=saturate(1.25-fwidth(yarn));
    weave=dot(aa,cos(yarn*6.28318+sin(yarn.yx*3.14159)*.65))*.10;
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
float3 softbox=pow(edge,4)*float3(.33,.72,1.15)+rim*float3(.27,.44,.57);
float left=pow(saturate(dot(N,normalize(float3(.2,-1,.32)))),5);
return base*light+spec+softbox*(ceramic?.85:.55+weave)+left*float3(.52,.41,.34);
