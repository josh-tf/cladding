using UnrealBuildTool;

public class Cladding : ModuleRules
{
    public Cladding(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        CppStandard = CppStandardVersion.Cpp20;
        // Same list as Teleport Logistics: FactoryGame's public headers pull these in.
        PublicDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "FactoryGame", "SML", "AbstractInstance",
            "InputCore", "Slate", "SlateCore", "UMG", "NetCore", "PhysicsCore",
            "DeveloperSettings", "GeometryCollectionEngine", "AnimGraphRuntime", "AssetRegistry",
            "NavigationSystem", "AIModule", "GameplayTasks", "RenderCore", "CinematicCamera",
            "Foliage", "GameplayTags", "EnhancedInput"
        });
        // scripts/self-test.sh: the in-game checks (Private/SelfTest.inl) are compiled into test builds only.
        bool SelfTest = System.Environment.GetEnvironmentVariable("CLADDING_SELFTEST") == "1";
        PrivateDefinitions.Add("CLADDING_SELFTEST=" + (SelfTest ? "1" : "0"));
    }
}
