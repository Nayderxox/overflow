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
        // Links compiled C++20 overflow_core shared library and stages runtime DLL/SO/DYLIB.
        string BuildReleaseDir = Path.Combine(RepoRoot, "build", "Release");
        string BuildRootDir = Path.Combine(RepoRoot, "build");
        if (Target.Platform == UnrealTargetPlatform.Win64)
        {
            string LibPath = Path.Combine(BuildReleaseDir, "overflow_core_shared_imp.lib");
            string DllPath = Path.Combine(BuildReleaseDir, "overflow_core.dll");
            if (File.Exists(LibPath))
            {
                PublicAdditionalLibraries.Add(LibPath);
                PublicDefinitions.Add("OVERFLOW_CORE_SHARED=1");
            }
            if (File.Exists(DllPath))
            {
                RuntimeDependencies.Add("$(BinaryOutputDir)/overflow_core.dll", DllPath);
            }
        }
        else if (Target.Platform == UnrealTargetPlatform.Linux)
        {
            string SoPath = Path.Combine(BuildRootDir, "liboverflow_core.so");
            if (File.Exists(SoPath))
            {
                PublicAdditionalLibraries.Add(SoPath);
                RuntimeDependencies.Add("$(BinaryOutputDir)/liboverflow_core.so", SoPath);
            }
        }
        else if (Target.Platform == UnrealTargetPlatform.Mac)
        {
            string DylibPath = Path.Combine(BuildRootDir, "liboverflow_core.dylib");
            if (File.Exists(DylibPath))
            {
                PublicAdditionalLibraries.Add(DylibPath);
                RuntimeDependencies.Add("$(BinaryOutputDir)/liboverflow_core.dylib", DylibPath);
            }
        }
    }
}
