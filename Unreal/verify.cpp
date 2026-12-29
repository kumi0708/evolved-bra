#include "Source/EvolvedBra/FemCheck.h"
#include <iostream>

int main(int argc,char** argv){
    int failed=0;
    for(int k=1;k<argc;k++){
        LabFem::Check check;
        check.run(argv[k],"States/run.motion");
        std::cout<<argv[k]<<" "<<(check.passed()?"PASS":check.complete?"FAIL":"INCOMPLETE")
            <<" max "<<check.position*1000<<" mm, "<<check.velocity<<" m/s at "<<check.worst
            <<", RMS "<<check.rms<<" m/s"<<std::endl;
        if(!check.passed())failed++;
    }
    return argc<2?1:failed;
}
