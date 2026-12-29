using UnrealBuildTool;

public class EvolvedBraTarget : TargetRules
{
    public EvolvedBraTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        ExtraModuleNames.Add("EvolvedBra");
    }
}
