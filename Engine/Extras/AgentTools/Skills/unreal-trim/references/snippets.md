# Config and code snippets

Starting points, each from a project where it was measured. Adapt names; measure every one on your build; keep the comments
that say why (the next agent needs them).

## 1. A minimal client game target (Target.cs)

```csharp
using System.Collections.Generic;
using System.IO;
using UnrealBuildTool;

public class MyGameTarget : TargetRules
{
    public MyGameTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        ExtraModuleNames.Add("MyGame");

        // Source-built engine only: link the engine plugins the game uses and nothing else. Every engine plugin the game needs
        // at run time must be listed (a missing one is a failed load or a missing class in a Development log).
        if (!bIsEngineInstalled)
        {
            bAllowEnginePluginsEnabledByDefault = false;
            EnablePlugins.AddRange(new[] { "EnhancedInput", "Niagara", "ACLPlugin" /* + what the content and code need */ });
        }

        if (!bIsEngineInstalled && Configuration == UnrealTargetConfiguration.Shipping)
        {
            BuildEnvironment = TargetBuildEnvironment.Unique;   // required to change engine-wide switches
            bUseAdaptiveUnityBuild = false;
            bWithServerCode = false;                            // client only
            bCompileICU = false;                                // English only (also drop ICU data from the pak)
            bCompileCEF3 = false;
            bCompileRecast = false;                             // no navmesh at run time
            bCompileNavmeshSegmentLinks = false;
            bCompileNavmeshClusterLinks = false;
            bCompileChaosVisualDebuggerSupport = false;
            bCompileRewindDebuggerSupport = false;
            bWithPerfCounters = false;
            bUseGameplayDebugger = false;
            bUseGameplayDebuggerCore = false;
            bCompileAsioSSLSupport = false;
            bCompileIoStoreOnDemand = false;
            bEnableTraceSecureConnection = false;
            GlobalDefinitions.Add("UE_WITH_CVAR_HELP_TEXT=0");   // console help sentences out of the binary
            bCreateMapFile = true;                              // the linker map, for attribution (Windows)

            // Size optimisation for code that does not run per frame only (a list from instruction counts, one module per
            // line). Never the whole engine: it costs frame time. Needs the performance gate.
            string ColdList = Path.Combine(ProjectFile.Directory.FullName, "Config", "OptimizeForSize.txt");
            if (File.Exists(ColdList))
            {
                var Modules = new List<string>(OptimizeForSizeModules ?? new string[0]);
                foreach (string Line in File.ReadAllLines(ColdList))
                {
                    string M = Line.Trim();
                    if (M.Length > 0 && !M.StartsWith("#")) { Modules.Add(M); }
                }
                OptimizeForSizeModules = Modules.ToArray();
            }
        }

        // Development and Test only: the asset read logger (-LogAssetReads). Target-wide: the game rebuilds.
        if (Configuration != UnrealTargetConfiguration.Shipping)
        {
            GlobalDefinitions.Add("UE_ENABLE_ASSET_READ_LOGGER=1");
        }
    }

    // Disabled plugins stay disabled even when a kept plugin lists them as dependencies. In 5.9 this is one line:
    //     bDisabledPluginsOverrideDependencies = true;
    // (the build drops those dependencies and the run-time plugin manager follows it). On an engine without the option:
    public override bool ShouldIgnorePluginDependency(PluginInfo ReferencerInfo, PluginReferenceDescriptor Dependency)
    {
        return base.ShouldIgnorePluginDependency(ReferencerInfo, Dependency)
            || DisablePlugins.Exists(P => string.Equals(P, Dependency.Name, System.StringComparison.OrdinalIgnoreCase));
    }
    // Without the 5.9 run-time half, a dependency the build never compiled can still be enabled at run time.
}

// 5.9: the same in one line, plus the client-only switches (Engine/Config/TrimProfiles/WebMinimal.json):
//     ApplyTrimProfile(Target.Platform == UnrealTargetPlatform.Win64 ? "DesktopMinimal" : "WebMinimal");
//     bCompileRecast = false;   // overrides go after the call
// and the size-report outputs for code attribution (linker map on Windows; wasm-ld map and symbol map on the web):
//     bWriteSizeReport = true;  // or UBT -WriteSizeReport
```

For the web target (5.9's Wasm platform, `WasmPlatform.*` in the Target.cs): no static destructors
(`WasmPlatform.ExtraCompileArgs = "-fc++-static-destructors=thread-local";`), a cold list for `-Oz` (`OptimizeForSizeModules`
with `WasmPlatform.bHonorSizeOptimization = true;` or UBT `-WasmSizeOpt`: the Wasm toolchain then compiles listed modules
at -Oz, `SizeAndSpeed` at -Os), the link level (`WasmPlatform.LinkOptimization`
or UBT `-WasmLinkOpt=-Oz`; default -O3 for Shipping and Test, -O1 otherwise), duplicate-function elimination on
non-Shipping links (`WasmPlatform.bDuplicateFunctionElimination = true;` or `-WASMDFE`) when the function count nears the
browser's limit, LTO only with a performance gate (`WasmPlatform.LTO = "thin"`), keep logging if the harness reads the log.

Put the WasmPlatform compile lines above (ExtraCompileArgs, bHonorSizeOptimization, LTO) inside
`if (Target.Platform.ToString() == "Wasm")`, and use them only with an engine built from source. An installed (Launcher)
engine refuses them in a Target.cs with UBT's shared build environment error, and if they're set outside a Wasm check it
refuses the project's other targets too, Win64 included. With an installed engine, use -WasmSizeOpt or -WASMLTO= on the
command line instead: they reach only the project's own modules, and UBT warns.

## 2. Cut a Build.cs edge for the game only

```csharp
// In the kept module's Build.cs: the editor and the cook keep the dependency; the trimmed game does not.
bool bTrim = Target.Type != TargetType.Editor && Target.GlobalDefinitions.Contains("MYGAME_TRIM=1");
if (!bTrim)
{
    PrivateDependencyModuleNames.Add("SomePluginRuntime");
}
PrivateDefinitions.Add("WITH_SOMEPLUGIN=" + (bTrim ? "0" : "1"));
// Guard the module's #include lines and call sites with #if WITH_SOMEPLUGIN (never around UPROPERTY/UFUNCTION members).
```

## 3. Editor-only plugin (.uproject)

```json
{ "Name": "GeometryCollectionPlugin", "Enabled": true, "TargetAllowList": [ "Editor" ] }
```

## 4. Packaging (DefaultGame.ini, or the platform's Game.ini)

```ini
[/Script/UnrealEd.ProjectPackagingSettings]
bSkipMovies=True
bSkipEditorContent=True
InternationalizationPreset=English
!CulturesToStage=ClearArray
+CulturesToStage=en
+DirectoriesToNeverCook=(Path="/Game/Dev")
+DirectoriesToNeverCook=(Path="/SomePlugin/Examples/")
PackageCompressionLevel_Distribution=9
PackageAdditionalCompressionOptions=-iostorepatchpaddingalign=0
; web: chunking on for late chunks (with a chunk assignment); Brotli siblings come from the platform's staging step
bGenerateChunks=True

[Staging]
; the engine's English strings are the source text: the English engine locres is not needed
+DisallowedLocalizationTargets=Engine
```

## 5. Pak rules (Config/DefaultPakFileRules.ini; the first matching section wins)

```ini
; Fallback font faces for scripts the game never shows. Shipping only. In a chunked build every exclusion needs
; bOverrideChunkManifest, or UAT skips it for files the cook gave a chunk.
[TrimExcludeUnusedFonts]
Targets="Shipping"
bExcludeFromPaks=true
bOverrideChunkManifest=true
+Files=".../Engine/Content/Slate/Fonts/DroidSansFallback.ttf"
+Files=".../Engine/Content/EngineFonts/Faces/DroidSansFallback.ufont"
+Files=".../Engine/Content/Slate/Fonts/NotoNaskhArabicUI-Regular.ttf"
+Files=".../Engine/Content/Slate/Fonts/NotoSansThai-Regular.ttf"
+Files=".../Engine/Content/Slate/Fonts/DroidSansMono.ttf"

; Editor Slate styles no game widget draws.
[TrimExcludeEditorSlate]
Targets="Shipping"
bExcludeFromPaks=true
bOverrideChunkManifest=true
+Files=".../Engine/Content/Slate/Automation/..."
+Files=".../Engine/Content/Slate/Launcher/..."
+Files=".../Engine/Content/Slate/Testing/..."
+Files=".../Engine/Content/Slate/Tutorials/..."
+Files=".../Engine/Content/Slate/CrashTracker/..."
+Files=".../Engine/Content/Slate/MessageLog/..."
+Files=".../Engine/Content/Slate/Docking/..."

; Data files the Shipping game never opens, as an allow-list: inside one section the last matching line wins and a leading "-"
; un-matches. Filters match the file's source path (".../Data/...", not ".../MyGame/Data/...").
[TrimExcludeUnreadData]
Targets="Shipping"
bExcludeFromPaks=true
bOverrideChunkManifest=true
+Files=".../Data/Levels/*"
+Files="-.../Data/Levels/manifest.json"

; Web: wave data into the late chunk (the .uasset stays in chunk 0 so references resolve; the .ubulk waits). `*` stays inside
; one folder; `...` crosses folders.
[TrimLateWaveData]
bOverrideChunkManifest=true
OverridePaks="pakchunk1"
+Files=".../MyGame/Content/Audio/.../*.ubulk"
```

## 6. Renderer and shader switches (DefaultEngine.ini; read-only: restart the editor, recook)

```ini
[/Script/Engine.RendererSettings]
r.PathTracing=0
r.MegaLights.Supported=0
r.Nanite.AllowSplineMeshes=0
r.Nanite.AllowSkinnedMeshes=0
r.ClusteredDeferredShading.EnableForProject=False
r.SupportLowQualityLightmaps=False
r.VirtualTextures=False
r.MeshPaintVirtualTexture.Support=False
; no baked lighting: pair with the Lumen material AO switch below, or the image darkens
r.AllowStaticLighting=False

[ConsoleVariables]
r.HairStrands.Enable=0
r.Lumen.ScreenProbeGather.MaterialAO=0

[/Script/WindowsTargetPlatform.WindowsTargetSettings]
; only inline ray tracing is used: no ray-generation, hit and miss shaders
RayTracingMode=Inline
!D3D11TargetedShaderFormats=ClearArray
!VulkanTargetedShaderFormats=ClearArray
!D3D12TargetedShaderFormats=ClearArray
+D3D12TargetedShaderFormats=PCD3D_SM6

[/Script/Engine.TextureEncodingProjectSettings]
; lossy (small, uniform): a user decision with a look sheet
bFinalUsesRDO=True
FinalRDOLambda=30
```

## 7. The cooking platform's device profile (textures, animation, effects, material quality)

```ini
[Wasm DeviceProfile]
; one entry per group after a ClearArray (a second entry for a group breaks the index-by-group fill)
!TextureLODGroups=ClearArray
+TextureLODGroups=(Group=TEXTUREGROUP_World, MaxLODSize=512, OptionalMaxLODSize=512, LODBias=0, MinMagFilter=aniso, MipFilter=linear)
+TextureLODGroups=(Group=TEXTUREGROUP_WorldNormalMap, MaxLODSize=256, OptionalMaxLODSize=256, LODBias=0, MinMagFilter=aniso, MipFilter=linear)
+TextureLODGroups=(Group=TEXTUREGROUP_Character, MaxLODSize=512, OptionalMaxLODSize=512, LODBias=0, MinMagFilter=aniso, MipFilter=linear)
+TextureLODGroups=(Group=TEXTUREGROUP_UI, MaxLODSize=2048, OptionalMaxLODSize=2048, LODBias=0, MinMagFilter=linear, MipFilter=point)
; ... every group the project uses (list them all; missing groups fall back to the parent profile, then 16384)
+CVars=a.StripFramesOnCompression=1
+CVars=a.StripOddFramesWhenFrameStripping=1
+CVars=fx.Niagara.QualityLevel=0
+CVars=r.MaterialQualityLevel=0
```

Per group, `LossyCompressionAmount=TLCA_Highest` (RDO lambda 40) on groups seen from far (world props, effects, HLOD,
impostors) is a further lossy step: look-check it. `OptionalMaxLODSize` below `MaxLODSize` moves top mips to optional
containers: only with a loader that defers them.

## 8. Discard unused material quality levels (per shader format the platform cooks)

```ini
[ForwardShadingQuality_<ShaderFormat> ShaderPlatformQualitySettings]
; 0 Low (kept), 1 High, 2 Medium, 3 Epic (discarded); keep the level the platform renders and pin r.MaterialQualityLevel to it
QualityOverrides[0]=(bDiscardQualityDuringCook=False,bEnableOverride=True)
QualityOverrides[1]=(bDiscardQualityDuringCook=True,bEnableOverride=False)
QualityOverrides[2]=(bDiscardQualityDuringCook=True,bEnableOverride=False)
QualityOverrides[3]=(bDiscardQualityDuringCook=True,bEnableOverride=False)
```

## 9. Audio cook overrides for a platform

```ini
; The platform's DataDrivenPlatformInfo.ini must name the settings section, or none of the keys act at cook:
; [DataDrivenPlatformInfo] TargetSettingsIniSectionName=/Script/<Platform>TargetPlatform.<Platform>TargetSettings
[/Script/<Platform>TargetPlatform.<Platform>TargetSettings]
CompressionQualityModifier=0.45
SoundCueCookQualityIndex=3
MaxSampleRate=32000.000000
HighSampleRate=24000.000000
MedSampleRate=16000.000000
LowSampleRate=12000.000000

[Audio]
; measure the formats the platform decodes (RAD was 33 % smaller than Bink Audio on the same waves on one web game)
PlatformFormat=RADA
PlatformStreamingFormat=RADA
```

## 10. Substitutes at cook time (DefaultEngine.ini)

```ini
[CoreRedirects]
; A: to a same-name stub package (keeps the original out of the cook)
+PackageRedirects=(OldName="/Game/Effects/T_HugeNoise",NewName="/MyTrim/Stubs/Game/Effects/T_HugeNoise")
; B: package + object pair to an existing cheap asset of the same class
+PackageRedirects=(OldName="/Game/Audio/Amb_Quad_Loop",NewName="/Game/Audio/Amb_Stereo_Loop")
+ObjectRedirects=(OldName="/Game/Audio/Amb_Quad_Loop.Amb_Quad_Loop",NewName="/Game/Audio/Amb_Stereo_Loop.Amb_Stereo_Loop")
; Not: an ObjectRedirect alone (the original still cooks); Removed=true for soft references (does nothing); redirects of
; /Engine/ or engine-plugin content to project stubs (the editor loads it before the project mounts).
```

## 11. Game feature plugins the game does not ship

```ini
[/Script/GameFeatures.GameFeaturesSubsystemSettings]
+DisabledPlugins=SomeSeasonalFeature
```

## 12. Commands (see measure and validate for the full set)

```bat
:: module graph
Engine\Build\BatchFiles\RunUBT.bat MyGame Win64 Shipping -Project=<p>.uproject -Mode=JsonExport -OutputFile=target.json
:: what the cook would take and why
UnrealEditor-Cmd.exe <p>.uproject -run=cook -targetplatform=Windows -CookList -showrejected -cookshowinstigators -unattended -nopause -nosplash
:: container listing and imports
Engine\Binaries\Win64\UnrealPak.exe IoStore -List=<Paks>\*.utoc -csv=utoc.csv
Engine\Binaries\Win64\UnrealPak.exe IoStore -Describe=<Paks>\global.utoc -DumpToFile=describe.txt
:: a used set
MyGame.exe -LogAssetReads=<run>\asset_reads.csv
```
