using UnrealBuildTool;

public class EvolvedBraEditorTarget : TargetRules
{
    public EvolvedBraEditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        ExtraModuleNames.Add("EvolvedBra");
    }
}
