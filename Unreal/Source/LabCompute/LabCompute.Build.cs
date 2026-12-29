using UnrealBuildTool;

public class LabCompute : ModuleRules
{
    public LabCompute(ReadOnlyTargetRules Target) : base(Target)
    {
        PublicDependencyModuleNames.Add("Core");
        PrivateDependencyModuleNames.AddRange(new[] {"RHI","RenderCore"});
    }
}
