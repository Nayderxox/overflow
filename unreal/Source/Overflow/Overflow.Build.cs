using System.IO;
using UnrealBuildTool;

public class Overflow : ModuleRules
{
    public Overflow(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "HTTP",
            "Json",
            "JsonUtilities"
        });

        string RepoRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", ".."));
        string CoreInclude = Path.Combine(RepoRoot, "core", "include");
        PublicIncludePaths.Add(CoreInclude);

        // L7-HOOK: UE5_CORE_LINK
        // Point this to the platform-matched Release build of overflow_core.lib / liboverflow_core.a
        string BuildReleaseDir = Path.Combine(RepoRoot, "build", "Release");
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            string LibPath = Path.Combine(BuildReleaseDir, "overflow_core_shared_imp.lib");
            if (File.Exists(LibPath))
            {
                PublicAdditionalLibraries.Add(LibPath);
                PublicDefinitions.Add("OVERFLOW_CORE_SHARED=1");
            }
        }
    }
}
