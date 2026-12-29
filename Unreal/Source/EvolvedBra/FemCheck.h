#pragma once
#include "Fem.h"

namespace LabFem {
struct Check {
    float position=0,velocity=0;
    double rms=0;
    size_t worst=0;
    bool complete=false;

    bool passed() const {return complete&&position<=1.e-5f&&velocity<=.01f;}
    void run(const std::filesystem::path& key,const std::filesystem::path& motion){
        State state;
        std::vector<V> x,v;
        auto model=key,reference=key;
        model+=".fem";
        reference+=".check";
        if(!state.load(model,motion)||!Reader(reference).read(x,v)||
            x.size()!=state.x.size()||v.size()!=state.v.size())return;
        for(int i=0;i<20;i++)if(!state.advance())return;
        for(size_t i=0;i<x.size();i++){
            float dx=length(x[i]-state.x[i]),dv=length(v[i]-state.v[i]);
            if(!std::isfinite(dx)||!std::isfinite(dv))return;
            position=std::max(position,dx);
            if(dv>velocity){velocity=dv;worst=i;}
            rms+=dv*dv;
        }
        rms=std::sqrt(rms/v.size());
        complete=true;
    }
};
}
