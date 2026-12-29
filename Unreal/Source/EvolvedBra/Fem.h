#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <vector>
#if defined(UE_BUILD_DEVELOPMENT)
#include "Async/ParallelFor.h"
#endif

// SI units. Column-major deformation gradients. CPU port of solver.py.
namespace LabFem {
struct V {
    float x,y,z;
    V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
    V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
    V operator*(float b) const { return {x*b,y*b,z*b}; }
    V operator/(float b) const { return {x/b,y/b,z/b}; }
    // Fused accumulation limits cancellation in thin, stiff membrane elements.
    void add(V a,float b){
        x=std::fma(a.x,b,x); y=std::fma(a.y,b,y); z=std::fma(a.z,b,z);
    }
    void operator+=(V b){ *this=*this+b; }
    void operator-=(V b){ *this=*this-b; }
};
inline float dot(V a,V b){return std::fma(a.z,b.z,std::fma(a.y,b.y,a.x*b.x));}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float length(V a){return std::sqrt(dot(a,a));}
inline V unit(V a){return a/std::max(1.e-12f,length(a));}
struct Pose {
    V p,q; float w; V speed,omega;
    V rotate(V a,float sign=1) const {return a+cross(q,a*(sign*w)+cross(q,a))*2;}
    V local(V a) const {return rotate(a-p,-1);}
    V relative(V a,V v) const {return rotate(v-speed-cross(omega,a-p),-1);}
};
struct Matrix {
    V a,b,c;
    V operator*(V r) const {return a*r.x+b*r.y+c*r.z;}
    void outer(V u,V v){a.add(u,v.x);b.add(u,v.y);c.add(u,v.z);}
    float det() const {return dot(a,cross(b,c));}
    V transpose(V u) const {return {dot(a,u),dot(b,u),dot(c,u)};}
};
struct Reader {
    std::ifstream file;
    explicit Reader(const std::filesystem::path& path):file(path,std::ios::binary){
        char tag[4]{};
        if(!file.read(tag,4)||std::string(tag,4)!="FEM1") file.setstate(std::ios::failbit);
    }
    template<class T> bool block(std::vector<T>& a){
        uint32_t n=0;
        if(!file.read(reinterpret_cast<char*>(&n),4)||!n||n%sizeof(T)||n>64000000) return false;
        a.resize(n/sizeof(T));
        return bool(file.read(reinterpret_cast<char*>(a.data()),n));
    }
    template<class... T> bool read(T&... a){return (block(a)&&...);}
};
using Pair=std::array<int,2>;
using XY=std::array<float,2>;
using Four=std::array<float,4>;
struct State {
    static constexpr int nx=75,ny=55,off=37125,skin=nx*ny;
    static constexpr float dt=0.00004f;
    std::vector<V> x,x0,v,f,grad,fiber,center,axis,stick,gir,girv;
    std::vector<float> mass,weight,qweight,area,backArea,radii,param,pressure,backPressure;
    std::vector<int> fixed,idx,strap,side,back,shape;
    std::vector<std::array<int,8>> hex;
    std::vector<std::array<float,9>> mat;
    std::vector<std::array<int,4>> quad;
    std::vector<Four> qm,spring;
    std::vector<XY> dg,comp,pre,shoulder;
    std::vector<Pair> edges,nearest;
    std::vector<Pose> poses;
    int step=0;
    bool load(const std::filesystem::path& model,const std::filesystem::path& motion){
        Reader r(model),m(motion);
        if(!m.read(poses,gir,girv)||gir.size()!=girv.size()||gir.size()%2||
            !r.read(x,x0,mass,fixed,hex,grad,weight,mat,fiber,quad,dg,qweight,qm,comp,pre)) return false;
        const size_t n=x.size(),h=hex.size(),q=quad.size();
        if(n<off+skin||n>100000||x0.size()!=n||mass.size()!=n||fixed.size()!=n||
           grad.size()!=64*h||weight.size()!=8*h||mat.size()!=h||fiber.size()!=h||
           dg.size()!=16*q||qweight.size()!=4*q||qm.size()!=q||comp.size()!=q||pre.size()!=q) return false;
        v.assign(n,{}); f.assign(n,{});
        auto valid=[n](const auto& cells){for(auto& cell:cells)for(int i:cell)if(i<0||size_t(i)>=n)return false;return true;};
        if(!valid(hex)||!valid(quad))return false;
        if(n==off+skin)return true;
        if(!r.read(edges,spring,idx,nearest,area,strap,side,center,axis,stick,back,backArea,radii,param,shape))return false;
        pressure.resize(idx.size()); backPressure.resize(back.size()); shoulder.resize(strap.size());
        for(auto a:{&idx,&strap,&back})for(int i:*a)if(i<0||size_t(i)>=n)return false;
        for(int i:side)if(i<0||i>1)return false;
        for(auto ij:nearest)if(ij[0]<1||ij[0]>=nx-1||ij[1]<1||ij[1]>=ny-1)return false;
        return valid(edges)&&spring.size()==edges.size()&&nearest.size()==idx.size()&&area.size()==idx.size()&&
            side.size()==strap.size()&&stick.size()==strap.size()&&center.size()==2&&axis.size()==2&&
            backArea.size()==back.size()&&param.size()==12&&shape.size()==2&&shape[0]>=2&&shape[1]>=2&&
            radii.size()==size_t(shape[0])*shape[1];
    }
    // Q1/P0: use a single mean volumetric pressure for all eight Gauss points.
    using Contributions=std::array<V,64>;
    void volume(size_t e,Contributions& out) const {
        const auto& nodes=hex[e]; const auto& k=mat[e];
        Matrix gradX[8]{};
        float rest=0,current=0;
        for(int q=0;q<8;q++){
            int t=int(e)*8+q;
            for(int a=0;a<8;a++)gradX[q].outer(x[nodes[a]],grad[8*t+a]);
            rest+=weight[t]; current+=weight[t]*gradX[q].det();
        }
        float pressure0=k[5]*(current/rest-1);
        for(int q=0;q<8;q++){
            int t=int(e)*8+q;
            Matrix F=gradX[q],D{};
            for(int a=0;a<8;a++)D.outer(v[nodes[a]],grad[8*t+a]);
            float J=std::max(F.det(),.05f);
            Matrix cof{cross(F.b,F.c),cross(F.c,F.a),cross(F.a,F.b)};
            Matrix C{F.transpose(F.a),F.transpose(F.b),F.transpose(F.c)};
            float i1=C.a.x+C.b.y+C.c.z,i2=.5f*(i1*i1-dot(C.a,C.a)-dot(C.b,C.b)-dot(C.c,C.c));
            float j=std::pow(J,-1.f/3); j*=j;
            float u=std::max(j*i1-3,0.f),w=std::max(j*j*i2-3,0.f);
            float w1=2*j*(k[0]+k[2]*w+2*k[3]*u),w2=2*j*j*(k[1]+k[2]*u+2*k[4]*w);
            auto column=[&](V a,V d,V c,V b){
                return (a-b*(i1/(3*J)))*w1+(a*i1-F*c-b*(2*i2/(3*J)))*w2+b*pressure0+
                    F*(F.transpose(d)+D.transpose(a))*(.5f*k[6]);
            };
            Matrix P{column(F.a,D.a,C.a,cof.a),column(F.b,D.b,C.b,cof.b),column(F.c,D.c,C.c,cof.c)};
            V fa=F*fiber[e]; float l=length(fa);
            if(l>k[8])P.outer(fa*(k[7]*(l-k[8])/l),fiber[e]);
            for(int a=0;a<8;a++)out[q*8+a]=(P*grad[t*8+a])*weight[t];
        }
    }
    void scatter(size_t e,const Contributions& values){
        for(int q=0;q<8;q++)for(int a=0;a<8;a++)
            f[hex[e][a]]-=values[8*q+a];
    }
#if defined(UE_BUILD_DEVELOPMENT)
    std::vector<Contributions> partial;
#endif
    void integrateVolume(){
#if defined(UE_BUILD_DEVELOPMENT)
        // Write exclusively owned element buffers, then sum in a fixed order.
        // This avoids atomic updates at nodes shared by adjacent elements.
        partial.resize(hex.size());
        constexpr int chunk=256;
        ParallelFor((int(hex.size())+chunk-1)/chunk,[this](int block){
            int end=std::min(int(hex.size()),(block+1)*chunk);
            for(int i=block*chunk;i<end;i++)volume(i,partial[i]);
        });
        for(size_t i=0;i<hex.size();i++)scatter(i,partial[i]);
#else
        Contributions values;
        for(size_t i=0;i<hex.size();i++){volume(i,values);scatter(i,values);}
#endif
    }
    void membrane(size_t e){
        auto& nodes=quad[e]; auto& k=qm[e];
        for(int q=0;q<4;q++){
            int t=int(e)*4+q;
            V A{},B{},D{},E{},P{},Q{};
            for(int a=0;a<4;a++){
                int i=nodes[a]; auto g=dg[t*4+a];
                float u=g[0]/pre[e][0],w=g[1]/pre[e][1];
                A.add(x[i],u); B.add(x[i],w); D.add(v[i],u); E.add(v[i],w);
            }
            // Use double trig before rounding to float. Platform-specific float
            // approximations can change the principal stress in stiff cloth.
            float theta=.5f*float(std::atan2(2.*dot(A,B),double(dot(A,A)-dot(B,B)+1.e-12f)));
            for(int b=0;b<2;b++){
                float c=float(std::cos(double(theta))),s=float(std::sin(double(theta)));
                V m=A*c+B*s; float l=std::max(length(m),.0001f); m=m/l;
                float kd=k[0]*(c*c+comp[e][0]*s*s);
                float T=std::max(kd*(l-1),-comp[e][1])+k[1]*std::max(l-k[2],0.f)+k[3]*dot(m,D*c+E*s);
                P+=m*(T*c); Q+=m*(T*s); theta+=1.5707963f;
            }
            for(int a=0;a<4;a++){
                auto g=dg[t*4+a];
                f[nodes[a]]-=(P*(g[0]/pre[e][0])+Q*(g[1]/pre[e][1]))*qweight[t];
            }
        }
    }
    V normal(int a) const {
        int i=a%nx,j=a/nx,k=off+a;
        return unit(cross(x[k+(i<nx-1)]-x[k-(i>0)],x[k+nx*(j<ny-1)]-x[k-nx*(j>0)]));
    }
    static V friction(V n,V vr,float pen,float kp,float cp,float mu,float ar){
        float vn=dot(vr,n),fn=ar*std::max(kp*pen-cp*vn,0.f);
        V vt=vr-n*vn;
        return n*fn-vt*std::min(ar*10*cp,mu*fn/(length(vt)+1.e-9f));
    }
    void contact(size_t e){
        int b=idx[e]; auto ij=nearest[e];
        int k=off+ij[0]+nx*ij[1];
        auto dist=[&](int a){V d=x[b]-x[a]; return dot(d,d);};
        float best=dist(k);
        for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++){
            int u=std::clamp(ij[0]+i,1,nx-2),w=std::clamp(ij[1]+j,1,ny-2);
            int a=off+u+w*nx;
            float l=dist(a);
            if(l<best){best=l;k=a;nearest[e]={u,w};}
        }
        V r=x[b]-x[k];
        int di=dot(r,x[k+1]-x[k-1])<0?-1:1,dj=dot(r,x[k+nx]-x[k-nx])<0?-nx:nx;
        V a=x[k+di]-x[k],d=x[k+dj]-x[k];
        float A=dot(a,a),B=dot(a,d),C=dot(d,d),det=std::max(A*C-B*B,1.e-16f);
        float s=std::clamp((C*dot(r,a)-B*dot(r,d))/det,0.f,1.f);
        float t=std::clamp((A*dot(r,d)-B*dot(r,a))/det,0.f,1.f);
        int nodes[]={k,k+di,k+dj,k+di+dj};
        float weights[]={(1-s)*(1-t),s*(1-t),(1-s)*t,s*t};
        V xs{},vs{},n{};
        for(int i=0;i<4;i++){
            int p=nodes[i]; float w=weights[i];
            xs+=x[p]*w; vs+=v[p]*w; n+=normal(p-off)*w;
        }
        n=unit(n);
        float pen=param[0]-dot(x[b]-xs,n);
        pressure[e]=0;
        if(pen>0&&pen<.03f){
            pressure[e]=param[1]*pen;
            V force=friction(n,v[b]-vs,pen,param[1],param[2],param[3],area[e]);
            f[b]+=force;
            for(int i=0;i<4;i++)f[nodes[i]]-=force*weights[i];
        }
    }
    void shoulderContact(size_t e,const Pose& p){
        int i=strap[e],s=side[e],g=2*std::min(step,int(gir.size()/2)-1)+s;
        V q=p.local(x[i])-center[s]-gir[g],d=q-axis[s]*dot(q,axis[s]);
        float l=std::max(length(d),1.e-6f),pen=param[4]-l;
        if(pen<=0){stick[e]=q;shoulder[e]={};return;}
        V n=d/l,vr=p.relative(x[i],v[i])-girv[g],u=q-stick[e];
        float vn=dot(vr,n),fn=std::max(800*pen-.1f*vn,0.f);
        V ft=(u-n*dot(u,n))*(-800);
        float a=length(ft),limit=param[5]*fn;
        if(a>limit){ft=ft*(limit/a);stick[e]=q+ft/800;shoulder[e]={fn,1};}
        else {ft-=(vr-n*vn)*.02f;shoulder[e]={fn,0};}
        f[i]+=p.rotate(n*fn+ft);
    }
    float radius(float y,float a) const {
        float j=std::clamp((y-param[6])/param[7],0.f,shape[0]-1.001f);
        float i=std::clamp((a-param[8])/param[9],0.f,shape[1]-1.001f);
        int k=int(j)*shape[1]+int(i);
        float u=i-int(i),w=j-int(j);
        auto row=[&](int b){return radii[b]*(1-u)+radii[b+1]*u;};
        return row(k)*(1-w)+row(k+shape[1])*w;
    }
    void rear(size_t e,const Pose& p){
        int i=back[e]; V q=p.local(x[i]); backPressure[e]=0;
        float a=std::atan2(q.x,q.z); if(a<0)a+=6.2831853f;
        if(q.y>.125f||a<1.25f||a>5.0332f)return;
        float h=std::sqrt(q.x*q.x+q.z*q.z);
        if(h<1.e-8f)return;
        float ra=(radius(q.y,a+.03f)-radius(q.y,a-.03f))/.06f;
        float ry=(radius(q.y+.004f,a)-radius(q.y-.004f,a))/.008f;
        V n{q.x/h-ra*q.z/(h*h),-ry,q.z/h+ra*q.x/(h*h)};
        float pen=(radius(q.y,a)+param[10]-h)/length(n);
        if(pen<=0||pen>.03f)return;
        backPressure[e]=1.5e6f*pen;
        f[i]+=p.rotate(friction(unit(n),p.relative(x[i],v[i]),pen,1.5e6f,300,param[11],backArea[e]));
    }
    // Spatial grid rebuilt every step. Each pair contributes equal and opposite forces.
    std::vector<int> head=std::vector<int>(32768),next=std::vector<int>(skin);
    void selfContact(){
        std::fill(head.begin(),head.end(),-1);
        auto key=[](int i,int j,int k){return (i&31)+((j&31)<<5)+((k&31)<<10);};
        for(int a=nx+1;a<skin-nx;a++){
            if(a%nx==0||a%nx==nx-1)continue;
            V p=x[off+a]*125;
            int i=int(std::floor(p.x)),j=int(std::floor(p.y)),k=int(std::floor(p.z));
            for(int u=i-1;u<=i+1;u++)for(int w=j-1;w<=j+1;w++)for(int z=k-1;z<=k+1;z++)
            for(int b=head[key(u,w,z)];b!=-1;b=next[b]){
                if(std::abs(a%nx-b%nx)<=4&&std::abs(a/nx-b/nx)<=4)continue;
                V d=x[off+a]-x[off+b]; float l=length(d);
                if(l<.005f&&l>1.e-6f&&dot(normal(a),normal(b))<0){
                    d=d/l;
                    V force=d*(80*(.005f-l)-.02f*dot(v[off+a]-v[off+b],d));
                    f[off+a]+=force;f[off+b]-=force;
                }
            }
            int cell=key(i,j,k);next[a]=head[cell];head[cell]=a;
        }
    }
    bool advance(){
        if(step+1>=int(poses.size()))return false;
        integrateVolume();
        for(size_t i=0;i<quad.size();i++)membrane(i);
        for(size_t e=0;e<edges.size();e++){
            int i=edges[e][0],j=edges[e][1];auto k=spring[e];
            V d=x[j]-x[i];float l=std::max(length(d),1.e-6f);d=d/l;
            float t=k[0]*(l-k[1]);if(k[3]>.5f)t=std::max(t,0.f);
            V force=d*(t+k[2]*dot(v[j]-v[i],d));f[i]+=force;f[j]-=force;
        }
        for(size_t i=0;i<idx.size();i++)contact(i);
        for(size_t i=0;i<strap.size();i++)shoulderContact(i,poses[step]);
        for(size_t i=0;i<back.size();i++)rear(i,poses[step]);
        selfContact();
        const Pose& p=poses[++step];
        for(size_t i=0;i<x.size();i++){
            if(fixed[i]){
                V r=p.rotate(x0[i]);x[i]=p.p+r;v[i]=p.speed+cross(p.omega,r);
            }else{
                v[i].add(f[i]/mass[i]+V{0,-9.81f,0},dt);x[i].add(v[i],dt);
            }
            f[i]={};
            if(!(dot(x[i],x[i])<100))return false;
        }
        return true;
    }
};
}

