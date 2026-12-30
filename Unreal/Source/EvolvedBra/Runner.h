#pragma once
#include "Engine/SkeletalMesh.h"
#include "Serialization/MemoryReader.h"
#include "Misc/FileHelper.h"
#if WITH_EDITOR
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#endif

// Use the installed MetaHuman reference meshes, without redistributing any
// Epic geometry. All rig coordinates here are lateral, vertical, forward (cm).
struct FRunner {
    using V=FVector3f;
    using Q=FQuat4f;
    enum Part : uint8 { Leg, Arm, Head, Eye, Hair, Tail, Shoe };
    struct Vertex { V P; Part Kind; float Weight; };
    TArray<Vertex> Bind;
    TArray<int32> Tri;
    TArray<FVector> Points,Normal;
    TArray<FVector2D> UV,Tag;
    TArray<FColor> Color;
    bool Created=false;
    Q Deltoid[2];
    V Shoulder[2];
    // Blend the existing shoulder patch over the top of the animated humerus.
    V ShoulderPatch(V v) const {
        int k=v.X>0;
        V axis(v.X>0?.177f:-.177f,.115f,0);
        float along=FMath::Clamp(.115f-v.Y,0.f,.152f);
        float scale=Ramp(-.016f,.095f,v.Y);
        V cross(v.X-axis.X,0,v.Z);
        float radius=cross.Size();
        if(radius>0.00001f)
            cross*=FMath::Min(1.f,(.043f+.008f*Ramp(.05f,.11f,v.Y))/radius);
        V patch=Shoulder[k]+Deltoid[k].RotateVector(V(0,-along,0)+cross*scale);
        return FMath::Lerp(patch,v,Ramp(.052f,.105f,v.Y));
    }
    static float Ramp(float a,float b,float x){return FMath::SmoothStep(a,b,x);}
    void Add(V p,Part kind,float tag,float w=0){
        Bind.Add(Vertex{p,kind,w});
        UV.Add(FVector2D(p.X,p.Y)*.01);
        Tag.Add(FVector2D(.01*p.Z,tag));
        Color.Add(FColor(26,28,40));
    }
    bool Import(bool face){
#if WITH_EDITOR
        const TCHAR* path=face?TEXT("/MetaHumanCharacter/Face/SKM_Face.SKM_Face"):TEXT("/MetaHumanCharacter/Body/IdentityTemplate/SKM_Body.SKM_Body");
        auto* sk=LoadObject<USkeletalMesh>(nullptr,path);
        if(!sk||!sk->GetImportedModel()||!sk->GetImportedModel()->LODModels.Num())return false;
        auto& lods=sk->GetImportedModel()->LODModels;
        auto& lod=lods[FMath::Min(face?2:1,lods.Num()-1)];
        int before=Tri.Num();
        for(auto& section:lod.Sections){
            FString slot=sk->GetMaterials()[section.MaterialIndex].MaterialSlotName.ToString();
            bool eye=slot.StartsWith(TEXT("eyeLeft"))||slot.StartsWith(TEXT("eyeRight"));
            if(face&&!eye&&!slot.StartsWith(TEXT("head_")))continue;
            int first=Bind.Num();
            for(auto& v:section.SoftVertices){
                V p(v.Position.X,v.Position.Z,v.Position.Y);
                if(face){Add(p,eye?Eye:Head,eye?9:5);continue;}
                bool arm=p.Y>89 && FMath::Abs(p.X)>14+(125-p.Y)*.24f;
                if(p.Y<94&&FMath::Abs(p.X)>30)arm=true;
                Add(p,arm?Arm:Leg,arm?1.6f:6.f);
            }
            for(uint32 t=0;t<section.NumTriangles;t++){
                int ids[3];bool keep=true;
                for(int k=0;k<3;k++){
                    int j=first+int(lod.IndexBuffer[section.BaseIndex+3*t+k])-int(section.BaseVertexIndex);
                    if(j<first||j>=Bind.Num()){keep=false;break;}
                    auto& v=Bind[j];
                    if(face?v.P.Y<139.f:(v.Kind==Leg&&v.P.Y>104))keep=false;
                    ids[k]=j;
                }
                if(keep&&Bind[ids[0]].Kind==Bind[ids[1]].Kind&&Bind[ids[1]].Kind==Bind[ids[2]].Kind)
                    Tri.Append(ids,3);
            }
        }
        UE_LOG(LogTemp,Display,TEXT("Runner %s %d triangles"),path,(Tri.Num()-before)/3);
        return Tri.Num()>before;
#else
        return false;
#endif
    }
    void Grid(int first,int rows,int cols){
        for(int y=0;y<rows;y++)for(int x=0;x<cols;x++){
            int i=first+y*(cols+1)+x,j=i+cols+1;
            Tri.Append({i,j,i+1,i+1,j,j+1});
        }
    }
    struct Response { V Blink, Breath, Effort; };
    int FaceStart=0;
    TArray<Response> Reactions;
    bool LoadCreator(){
        TArray<uint8> Bytes;
        if(!FFileHelper::LoadFileToArray(Bytes,*(FPaths::ProjectSavedDir()/TEXT("Rin.bin"))))return false;
        FMemoryReader R(Bytes);
        uint32 Version=0;
        int32 Sections=0;
        R<<Version<<Sections;
        if(Version!=0x52494E32||Sections<1||Sections>32)return false;
        FaceStart=Bind.Num();
        auto Map=[](V p){return V(p.X,p.Z,p.Y);};
        for(int j=0;j<Sections;j++){
            int Type=0,Count=0;
            R<<Type<<Count;
            if(Count<0||Count>100000||R.IsError())return false;
            int First=Bind.Num();
            for(int i=0;i<Count;i++){
                V p,blink,breath,effort;
                R<<p<<blink<<breath<<effort;
                if(R.IsError())return false;
                if(!Type)continue;
                // Place the eyes on the lab's neutral sight line.
                V v=Map(p)-V(0,7.1f,1.1f);
                Add(v,Type==1?Head:Eye,Type==1?5:9);
                // Align the existing lip pigment with the Creator lip seam.
                if(Type==1)UV.Last().Y+=.015f*(1-Ramp(153.6f,157.f,v.Y));
                Reactions.Add(Response{Map(blink),Map(breath),Map(effort)});
            }
            int Indices=0;
            R<<Indices;
            if(Indices<0||Indices>600000||Indices%3)return false;
            for(int t=0;t<Indices;t+=3){
                int a=0,b=0,c=0;R<<a<<b<<c;
                if(R.IsError()||FMath::Min3(a,b,c)<0||FMath::Max3(a,b,c)>=Count)return false;
                if(Type && FMath::Min3(Bind[First+a].P.Y,Bind[First+b].P.Y,Bind[First+c].P.Y)>=139)
                    Tri.Append({First+a,First+b,First+c});
            }
        }
        int Curves=0; R<<Curves;
        if(Reactions.IsEmpty()||Curves<1||Curves>5000)return false;
        // Render a deterministic subset of the Creator Groom as two-sided
        // ribbons. Keep the bound roots fixed and free only the low ponytail.
        for(int k=0;k<Curves;k++){
            int n=0;R<<n;
            if(n<2||n>16)return false;
            V curve[16];
            for(int j=0;j<n;j++){
                V p;R<<p;
                if(R.IsError())return false;
                curve[j]=V(p.X*1.07f,p.Z+12.55f,p.Y*1.1f-.3f);
            }
            if(k%2 && curve[n-1].Y>158)continue;
            int first=Bind.Num();
            V prior=V::ZeroVector;
            for(int j=0;j<n;j++){
                float t=float(j)/(n-1);
                V p=curve[j],dir=curve[FMath::Min(j+1,n-1)]-curve[FMath::Max(j-1,0)];
                float w=Ramp(0.f,1.f,t)*Ramp(0.f,11.f,161.8f-p.Y)*Ramp(6.f,9.f,-p.Z);
                V radial=p-V(0,162,1);
                if(w>.01f)radial=V(p.X,.25f,p.Z+10);
                V across=(dir^radial).GetSafeNormal();
                if((prior|across)<0)across=-across;
                prior=across;
                float width=(.19f+.055f*FMath::Sin(k*2.7f))*(1-.89f*t*t);
                for(float side:{-1.f,1.f}){
                    Add(p+side*width*across,Hair,7,w);
                    UV.Last()=FVector2D(k*.043f+side*.002f,t);
                }
            }
            Grid(first,n-1,1);
        }
        UE_LOG(LogTemp,Display,TEXT("Creator Rin: %d rig vertices, %d Groom source curves"),Reactions.Num(),Curves);
        return !R.IsError();
    }
    bool Init(){
        if(!Import(false)){Bind.Reset();Tri.Reset();return false;}
        int BodyVerts=Bind.Num(),BodyIndices=Tri.Num();
        bool Creator=LoadCreator();
        if(!Creator){
            Bind.SetNum(BodyVerts);UV.SetNum(BodyVerts);Tag.SetNum(BodyVerts);Color.SetNum(BodyVerts);
            Tri.SetNum(BodyIndices);Reactions.Reset();
            if(!Import(true)){Bind.Reset();Tri.Reset();return false;}
        }
        // Swept cap, tie and tapered locks. The scalp is anchored to the head;
        // only the ponytail receives phase-delayed secondary motion.
        int first=Bind.Num();
        for(int j=0;j<=20;j++)for(int i=0;i<=80;i++){
            float a=2*PI*i/80, c=FMath::Cos(a),s=FMath::Sin(a);
            float b=(.002f+.998f*j/20)*(1.86f-.68f*c-.11f*c*c+.04f*FMath::Cos(5*a));
            float r=FMath::Sin(b);
            float undercoat=Creator?.96f:1.f;
            Add(V(8.66f*r*s*undercoat,161.6f+11.6f*FMath::Cos(b)*undercoat,1.1f+11.7f*r*c*undercoat),Hair,7);
            UV.Last()=FVector2D(i/80.,j/20.);
        }
        Grid(first,20,80);
        FRandomStream rng(97);
        for(int strand=0;strand<(Creator?0:48);strand++){
            first=Bind.Num();
            float angle=strand*2.4f,spread=rng.FRandRange(.1f,1),len=rng.FRandRange(18,26);
            for(int j=0;j<=16;j++)for(int i=0;i<=7;i++){
                float t=j/16.f,a=2*PI*i/7,r=(1.25f-1.07f*t)*(1+.55f*FMath::Sin(PI*t));
                V p(FMath::Cos(angle)*(1.6f+3*t)*spread+r*FMath::Cos(a),
                    167+3*FMath::Sin(PI*t)-len*t*t+r*FMath::Sin(a),
                    -8-13*t+spread*FMath::Sin(angle)*(2+5*t)+r*FMath::Sin(a)*t);
                Add(p,Tail,7,t);UV.Last()=FVector2D(i/7.+strand,j/16.);
            }
            Grid(first,16,7);
        }
        // Shoe lasts follow each ankle, including the push-off rotation.
        for(float side:{-1.f,1.f}){
            first=Bind.Num();
            for(int j=0;j<=24;j++)for(int k=0;k<=24;k++){
                float t=j/24.f,a=k*PI/12;
                float rad=FMath::Pow(FMath::Max(.00001f,FMath::Sin(t*PI)),.29f);
                float upper=FMath::Max(0.f,FMath::Cos(a))*(10-5*Ramp(.32f,.82f,t));
                float h=1.2f+upper*rad+2.2f*FMath::Min(0.f,FMath::Cos(a))*rad+1.8f*Ramp(.8f,1,t);
                Add(V(side*(13.05f+1.5f*t)+5.5f*rad*FMath::Sin(a),h,-6.7f+t*27),Shoe,8);
            }
            Grid(first,24,24);
        }
        Points.SetNumUninitialized(Bind.Num());Normal.SetNumUninitialized(Bind.Num());
        return true;
    }
    struct Chain {
        V shoulder,elbow,hip,knee,ankle,upper,lower,thigh,calf,foot;
        Q arm,fore,leg,shin,shoe;
    };
    void Pose(UProceduralMeshComponent* mesh,const FQuat& view,float framing,float phase,float seconds,int move,Q chest,V shift,bool mannequin){
        if(Bind.IsEmpty())return;
        // Midstance occurs at the two minima of the FEM chest trajectory.
        const float a=phase*2*PI, offset=move==3?1.57f:2.16f;
        const float swing=FMath::Sin(a+offset);
        bool jump=move==2,walk=move>=3;
        float power=move==1?1.15f:walk?.62f:1;
        Chain rig[2];
        V pelvis=chest.RotateVector(V(0,-18,0))+shift+V(0,-19,0);
        pelvis.X*=.48f;
        Q twist(V(0,1,0),-.11f*swing*power);
        for(int k=0;k<2;k++){
            float s=k?1.f:-1.f, t=a+(k?0:PI)+offset;
            float stride=FMath::Sin(t)*power;
            auto& r=rig[k];
            r.shoulder=chest.RotateVector(V(s*16.6f,11.4f,0))+shift;
            r.upper=V(14.04f*s,125.71f,-2.19f);r.lower=V(28.50f*s,106.76f,-1.54f);
            // Elbow and wrist trail the shoulder on opposite half cycles.
            float up=jump?.4f+.8f*swing:-.19f-.66f*power*FMath::Sin(t-.13f);
            V d(.17f*s,-FMath::Cos(up),FMath::Sin(up));
            Shoulder[k]=chest.UnrotateVector(r.shoulder-shift)*.01f;
            Deltoid[k]=chest.Inverse()*Q::FindBetweenNormals(V(0,-1,0),d.GetSafeNormal());
            r.elbow=r.shoulder+26*d.GetSafeNormal();
            r.arm=Q::FindBetweenNormals((r.lower-r.upper).GetSafeNormal(),d.GetSafeNormal());
            float bend=up+(walk?.58f:1.52f)-.21f*FMath::Cos(t-.31f);
            V fd(-s*(.065f+.18f*FMath::Sin(bend)),-FMath::Cos(bend),FMath::Sin(bend));
            r.fore=Q::FindBetweenNormals(V(s*11.58f,-13.87f,14.18f).GetSafeNormal(),fd.GetSafeNormal());
            r.thigh=V(s*9.57f,84.03f,2.31f);r.calf=V(s*11.45f,43.84f,1.48f);r.foot=V(s*13.07f,7.15f,.07f);
            r.hip=pelvis+twist.RotateVector(V(s*10,-3,1));
            float flex=jump?.28f+.18f*swing:.28f+.59f*stride+(move==4?.25f:0);
            float recovery=.5f+.5f*FMath::Cos(t+.28f);
            float knee=jump?2*flex:.25f+(walk?.67f:1.66f)*recovery*recovery*power;
            V upper(-.055f*s,-FMath::Cos(flex),FMath::Sin(flex));
            V lower(.02f*s,-FMath::Cos(flex-knee),FMath::Sin(flex-knee));
            r.knee=r.hip+43*upper.GetSafeNormal();
            r.ankle=r.knee+39*lower.GetSafeNormal();
            if(move<2 || move==3){
                // Two-bone IK. In the contact interval the stance foot moves
                // backwards at constant treadmill speed. Blend to FK in flight.
                float u=FMath::UnwindRadians(t-PI);
                float contact=1-Ramp(walk?1.18f:.65f,walk?1.74f:1.18f,FMath::Abs(u));
                V target(s*7.5f,walk?-116.f:-119.5f,-u*(walk?15.f:25.f));
                V delta=FMath::Lerp(r.ankle,target,contact)-r.hip;
                float length=FMath::Clamp(delta.Size(),8.f,81.94f);
                V direction=delta.GetSafeNormal();
                V forward=V::VectorPlaneProject(V(0,0,1),direction).GetSafeNormal();
                float proj=(length*length+43*43-39*39)/(2*length);
                r.ankle=r.hip+length*direction;
                r.knee=r.hip+proj*direction+FMath::Sqrt(FMath::Max(0.f,43.f*43-proj*proj))*forward;
                upper=r.knee-r.hip;lower=r.ankle-r.knee;
                recovery*=1-contact;
            }
            r.leg=Q::FindBetweenNormals((r.calf-r.thigh).GetSafeNormal(),upper.GetSafeNormal());
            r.shin=Q::FindBetweenNormals((r.foot-r.calf).GetSafeNormal(),lower.GetSafeNormal());
            r.shoe=Q(V(1,0,0),.88f*recovery*power-.09f*stride);
        }
        V neck=chest.RotateVector(V(0,16,0))+shift;
        Q head=Q::Slerp(Q::Identity,chest,.32f);
        // A blink closes faster than it opens. Breathing spans multiple steps.
        float cycle=FMath::Fmod(seconds+2.56f,3.61f);
        float blink=Ramp(0,.055f,cycle)*(1-Ramp(.061f,.16f,cycle));
        float breath=(.52f+.39f*FMath::Sin(2*PI*seconds/2.47f)+.05f*FMath::Sin(2*a))*power;
        float effort=(.54f+.16f*FMath::Sin(2*a-.4f)+.2f*breath)*power;
        for(int i=0;i<Bind.Num();i++){
            const auto& b=Bind[i];V p=b.P,v;
            float s=p.X>=0?1.f:-1.f;
            auto& r=rig[p.X>=0];
            if(b.Kind==Arm){
                // Close the fingers gradually beyond the metacarpals.
                V hand(s*40.07f,92.89f,12.64f);
                V axis=V(s*11.58f,-13.87f,14.18f).GetSafeNormal();
                float along=(p-hand)|axis;
                float curl=Ramp(4,15,along);
                V lateral=p-hand-axis*along;
                p-=axis*(curl*2.7f)+V(s,0,0)*(curl*2.1f)+lateral*(.24f*curl);
                V u=r.shoulder+r.arm.RotateVector((p-r.upper)*1.09f);
                // Pull the cropped top edge into the overlapping shoulder patch.
                float cap=Ramp(121,128,p.Y);
                u=FMath::Lerp(u,r.shoulder,cap*.6f);
                V f=r.elbow+r.fore.RotateVector((p-r.lower)*1.09f);
                v=FMath::Lerp(f,u,Ramp(103,111,p.Y));
                Tag[i].Y=mannequin?2:1.6;
            }else if(b.Kind==Leg||b.Kind==Shoe){
                V upper=pelvis+twist.RotateVector((p-V(0,87,1))*1.08f);
                V leg=r.hip+r.leg.RotateVector((p-r.thigh)*1.07f);
                V shin=r.knee+r.shin.RotateVector((p-r.calf)*1.065f);
                V foot=r.ankle+r.shoe.RotateVector((p-r.foot)*1.065f);
                v=FMath::Lerp(foot,shin,Ramp(6,12,p.Y));
                v=FMath::Lerp(v,leg,Ramp(39,49,p.Y));
                v=FMath::Lerp(v,upper,Ramp(76,90,p.Y));
                if(p.Y>94){
                    V waist=chest.RotateVector(V(p.X*1.13f,-28+(p.Y-94)*1.08f,p.Z*1.15f))+shift;
                    v=FMath::Lerp(v,waist,Ramp(94,101,p.Y));
                }
                if(b.Kind==Leg)Tag[i].Y=p.Y<9?8:6;
            }else{
                if(Reactions.IsValidIndex(i-FaceStart)){
                    auto& f=Reactions[i-FaceStart];
                    p+=f.Blink*blink+f.Breath*breath+f.Effort*effort;
                }
                if(b.Kind==Hair && b.Weight>0){
                    // Length-preserving angular response about the hair tie.
                    // The distal strands lag the lateral and vertical impulses.
                    float w=b.Weight;
                    V tie(0,161.7f,-9.1f);
                    Q sway(V(0,0,1),.37f*power*w*FMath::Sin(a-1.1f*w));
                    Q lift(V(1,0,0),power*w*(.47f+.27f*FMath::Sin(2*a-1.8f*w)));
                    p=tie+(sway*lift).RotateVector(p-tie);
                }
                if(b.Kind==Tail){
                    float w=b.Weight;
                    p.X+=w*6*FMath::Sin(a-2*w);p.Y+=w*4*FMath::Sin(2*a-2.8f*w);
                    p.Z-=w*(3+3*FMath::Cos(2*a-2*w));
                }
                V anchor(0,143,0);
                v=neck+head.RotateVector(p-anchor);
                if(p.Y<149)v=FMath::Lerp(neck+chest.RotateVector(p-anchor),v,Ramp(142,149,p.Y));
                if(b.Kind==Head)Tag[i].Y=mannequin?2:5;
            }
            Points[i]=view.RotateVector(FVector(-v.Z,v.X,v.Y+framing));
            Normal[i]=FVector::ZeroVector;
        }
        for(int i=0;i<Tri.Num();i+=3){
            int x=Tri[i],y=Tri[i+1],z=Tri[i+2];
            FVector n=(Points[y]-Points[x])^(Points[z]-Points[x]);
            Normal[x]+=n;Normal[y]+=n;Normal[z]+=n;
        }
        for(auto& n:Normal)n=n.GetSafeNormal();
        if(!Created){
            mesh->CreateMeshSection(1,Points,Tri,Normal,UV,Tag,{},{},Color,{},false);
            Created=true;
        }else mesh->UpdateMeshSection(1,Points,Normal,UV,Tag,{},{},Color,{});
    }
};
