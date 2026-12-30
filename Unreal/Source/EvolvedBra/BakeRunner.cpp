#include "LabMode.h"
#if WITH_EDITOR
#include "Editor.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Serialization/BufferArchive.h"
#include "Misc/FileHelper.h"
#include "GroomAsset.h"
#include "HairDescription.h"
#include "HairAttributes.h"
#include "DNA.h"
#include "DNAReader.h"
#include "DNAUtils.h"
#include "SkelMeshDNAUtils.h"
#include "RigLogic.h"
#include "RigInstance.h"

// Evaluate the MetaHuman rig offline. The three responses are blended at
// render time with separate envelopes for eyelids, breathing and effort.
static bool BuildResponses(USkeletalMesh* Face,bool Custom,TArray<FTransform3f> (&Skin)[3]){
    auto* DefaultDNA=LoadObject<UDNA>(nullptr,TEXT("/MetaHumanCharacter/Face/SKM_Face_DNA.SKM_Face_DNA"));
    TSharedPtr<IDNAReader> Reader=Custom?USkelMeshDNAUtils::GetDNAReader(Face):DefaultDNA?DefaultDNA->GetDNAReader():nullptr;
    if(!Reader||Reader->GetRawControlCount()==0)return false;
    // The Creator mesh reader can be in source space. RigLogic evaluates
    // legacy UE joint axes, just like the engine's facial animation node.
    TArray<uint8> Buffer;
    SaveDNAToBuffer(Reader.Get(),EDNADataLayer::All,Buffer);
    Reader=LoadDNAFromBuffer(&Buffer,FDNAConfig::Legacy(ECoordinateSystemTransformPolicy::Transform));
    if(!Reader)return false;
    FRigLogic Rig(Reader.Get());
    FRigInstance Instance(&Rig);
    Instance.SetLOD(0);
    const auto& Ref=Face->GetRefSkeleton();
    TArray<int32> Map;
    Map.Init(-1,Ref.GetNum());
    int mapped=0;
    for(int i=0;i<Reader->GetJointCount();i++){
        FString Name=Reader->GetJointName(i);
        int Index=Ref.FindBoneIndex(FName(*Name));
        if(Index!=INDEX_NONE && Name.StartsWith(TEXT("FACIAL_"))){Map[Index]=i;mapped++;}
    }
    UE_LOG(LogTemp,Display,TEXT("Rin RigLogic custom=%d control count=%d mapped joints=%d"),Custom,Reader->GetRawControlCount(),mapped);
    if(!mapped)return false;
    TArray<FTransform3f> Neutral;
    for(int state=-1;state<3;state++){
        for(int c=0;c<Reader->GetRawControlCount();c++){
            FString Name=Reader->GetRawControlName(c);
            float w=0;
            if(state==0 && Name.Contains(TEXT("eyeBlink")))w=1;
            if(state==1){
                if(Name.EndsWith(TEXT(".jawOpen")))w=.24f;
                if(Name.Contains(TEXT("noseNostrilDilate")))w=.34f;
                if(Name.Contains(TEXT("mouthStretch"))&&!Name.Contains(TEXT("Close")))w=.12f;
            }
            if(state==2){
                if(Name.Contains(TEXT("eyeLidPress")))w=.19f;
                if(Name.Contains(TEXT("browDown")))w=.23f;
                if(Name.Contains(TEXT("eyeCheekRaise")))w=.12f;
            }
            Instance.SetRawControl(c,w);
        }
        Rig.Calculate(&Instance);
        auto Delta=Instance.GetJointOutputs();
        auto Rest=Rig.GetNeutralJointValues();
        TArray<FTransform3f> Global;
        for(int i=0;i<Ref.GetNum();i++){
            FTransform3f Local(Ref.GetRefBonePose()[i]);
            int j=Map[i]*10;
            if(j>=0 && j+9<Delta.Num() && j+9<Rest.Num()){
                FQuat4f R(Delta[j+3],Delta[j+4],Delta[j+5],Delta[j+6]);
                if(R.IsNormalized())Local.SetRotation(Local.GetRotation()*R);
                Local.AddToTranslation(FVector3f(Delta[j],Delta[j+1],Delta[j+2]));
            }
            if(i)Local*=Global[Ref.GetParentIndex(i)];
            Global.Add(Local);
            if(state>=0)Skin[state].Add(Neutral[i].Inverse()*Local);
        }
        if(state<0)Neutral=MoveTemp(Global);
    }
    return true;
}

#endif

bool ALabMode::BakeRunner()
{
#if WITH_EDITOR
    auto* Character=LoadObject<UMetaHumanCharacter>(nullptr,TEXT("/Game/RunnerCreator/MH_Rin.MH_Rin"));
    auto* Sub=GEditor->GetEditorSubsystem<UMetaHumanCharacterEditorSubsystem>();
    if(!Character || !Sub || !Sub->IsObjectAddedForEditing(Character))return false;
    const USkeletalMesh* Face=Sub->GetFaceEditMesh(Character);
    if(!Face||!Face->GetImportedModel())return false;
    auto& Lod=Face->GetImportedModel()->LODModels[2];
    const auto& Ref=Face->GetRefSkeleton();
    FBufferArchive Data;
    uint32 Version=0x52494E32;
    Data<<Version;
    int32 Num=Lod.Sections.Num();
    Data<<Num;
    UE_LOG(LogTemp,Display,TEXT("Rin face rig DNA=%d blendshapes=%d bones=%d"),Character->HasFaceDNA(),Character->HasFaceDNABlendshapes(),Ref.GetNum());
    TArray<FTransform3f> Skin[3];
    if(!BuildResponses(const_cast<USkeletalMesh*>(Face),Character->HasFaceDNA(),Skin))return false;
    for(auto& Sec:Lod.Sections){
        int32 Count=Sec.SoftVertices.Num();
        FString Slot=Face->GetMaterials()[Sec.MaterialIndex].MaterialSlotName.ToString();
        int32 Type=Slot.StartsWith(TEXT("head_"))?1:Slot.StartsWith(TEXT("eyeLeft"))?2:Slot.StartsWith(TEXT("eyeRight"))?3:0;
        Data<<Type<<Count;
        FBox3f Box(ForceInit);
        float Peak[3]={};
        for(auto& Vert:Sec.SoftVertices){
            FVector3f P=Vert.Position;
            Box+=P;
            Data<<P;
            for(int state=0;state<3;state++){
                FVector3f D=FVector3f::ZeroVector;
                float Total=0;
                for(int i=0;i<MAX_TOTAL_INFLUENCES;i++){
                    float w=Vert.InfluenceWeights[i];
                    if(w==0)continue;
                    int Index=Sec.BoneMap[Vert.InfluenceBones[i]];
                    D+=w*(Skin[state][Index].TransformPosition(P)-P);
                    Total+=w;
                }
                D/=FMath::Max(1.f,Total);
                Peak[state]=FMath::Max(Peak[state],D.Size());
                Data<<D;
            }
        }
        int32 Elements=Sec.NumTriangles*3;
        Data<<Elements;
        for(int i=0;i<Elements;i++){
            int Index=int(Lod.IndexBuffer[Sec.BaseIndex+i])-int(Sec.BaseVertexIndex);
            Data<<Index;
        }
        UE_LOG(LogTemp,Display,TEXT("Rin section %s vertices %d responses %.4f %.4f %.4f %s"),*Slot,Count,Peak[0],Peak[1],Peak[2],*Box.ToString());
    }
    auto* Hair=LoadObject<UGroomAsset>(nullptr,TEXT("/MetaHumanCharacter/Optional/Grooms/GroomAssets/Hair/Hair_S_LowPonytail/Hair_S_LowPonytail.Hair_S_LowPonytail"));
    if(!Hair)return false;
    const FHairDescription Desc=Hair->GetHairDescription();
    auto Positions=Desc.VertexAttributes().GetAttributesRef<FVector3f>(HairAttribute::Vertex::Position);
    auto Counts=Desc.StrandAttributes().GetAttributesRef<int32>(HairAttribute::Strand::VertexCount);
    if(!Positions.IsValid()||!Counts.IsValid())return false;
    FBox3f Bounds(ForceInit),Roots(ForceInit);
    int32 Offset=0,Curves=0;
    FBufferArchive Strands;
    for(int32 Strand=0;Strand<Desc.GetNumStrands();Strand++){
        int32 Length=Counts[FStrandID(Strand)];
        if(Length>=2 && (Strand%FMath::Max(1,Desc.GetNumStrands()/1900))==0){
            int32 Samples=FMath::Min(Length,16);
            Strands<<Samples;
            ++Curves;
            for(int32 j=0;j<Samples;j++){
                FVector3f P=Positions[FVertexID(Offset+j*(Length-1)/(Samples-1))];
                if(!j)Roots+=P;
                Bounds+=P;
                Strands<<P;
            }
        }
        Offset+=Length;
    }
    UE_LOG(LogTemp,Display,TEXT("Rin groom %d of %d curves %s roots %s"),Curves,Desc.GetNumStrands(),*Bounds.ToString(),*Roots.ToString());
    Data<<Curves;
    Data.Serialize(Strands.GetData(),Strands.Num());
    return FFileHelper::SaveArrayToFile(Data,*(FPaths::ProjectSavedDir()/TEXT("Rin.bin")));
#else
    return false;
#endif
}
