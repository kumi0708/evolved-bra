using UnrealBuildTool;
public class EvolvedBra : ModuleRules
{
    public EvolvedBra(ReadOnlyTargetRules Target) : base(Target)
    {
        PublicDependencyModuleNames.AddRange(new[] {"Core","CoreUObject","Engine","InputCore","ProceduralMeshComponent"});
        PrivateDependencyModuleNames.Add("LabCompute");
        if(Target.bBuildEditor) PrivateDependencyModuleNames.AddRange(new[] {"UnrealEd","MetaHumanCharacter","MetaHumanCharacterEditor","HairStrandsCore","MeshDescription","RigLogicModule"});
        // Shared editor PCHs are built for the engine's baseline ISA.
        PCHUsage = PCHUsageMode.NoPCHs;
        if (Target.Platform == UnrealTargetPlatform.Win64 && System.Runtime.Intrinsics.X86.Avx2.IsSupported &&
            System.Runtime.Intrinsics.X86.Fma.IsSupported)
            MinCpuArchX64 = MinimumCpuArchitectureX64.AVX2;
    }
}
