// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class UnrealCanvasBridge : ModuleRules
{
	public UnrealCanvasBridge(ReadOnlyTargetRules Target) : base(Target)
	{
		// UE_PYTHON_DIR: the engine's Python folder for this build (include path only: Python isn't linked)
		PrivateIncludePathModuleNames.Add("Python3");

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			// FHttpRequestPtr appears in Public/Install/UnrealCanvasInstaller.h and UnrealCanvasRemoteCatalog.h.
			"HTTP",
		});

		// The punch's native splat preview links the GaussianSplat plugin directly
		// (unlike the reflection-resolved Gsplat spawn tools), so the splat handler,
		// splat conversion kind, and transient splat import compile only where the
		// plugin exists. UNREALCANVAS_HAS_GSPLAT gates them. Where they compile, this
		// module's DLL imports GaussianSplat's, so it loads only where that plugin is
		// mounted.
		bool bHasGaussianSplat = System.IO.Directory.Exists(
			System.IO.Path.Combine(EngineDirectory, "Plugins", "GaussianSplat"));
		PrivateDefinitions.Add("UNREALCANVAS_HAS_GSPLAT=" + (bHasGaussianSplat ? "1" : "0"));
		if (bHasGaussianSplat)
		{
			PrivateDependencyModuleNames.Add("GaussianSplat");
		}

		// IMainFrameModule, reached through the module manager: the editor registry waits for the main
		// window to know whether this process has a level editor.
		PrivateIncludePathModuleNames.Add("MainFrame");

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// Hole-punch spike: FAdvancedPreviewScene for asset-editor-parity
			// lighting in the tracked preview viewport.
			"AdvancedPreviewScene",
			// EAP usage telemetry: FAnalyticsEventAttribute (Analytics) fed to
			// FEngineAnalytics (Engine). UnrealCanvasBridge is the only sender in the
			// chain — see UnrealCanvasBridgeTelemetry.h.
			"Analytics",
			// Promotion's center-at-ground: vertex translation via MeshDescription.
			"MeshDescription",
			"StaticMeshDescription",
			// UUnrealCanvasAssetConversionCache. It moved to the UnrealCanvasGraph plugin so the
			// native Slate viewers can mount converted assets without linking this
			// module -- the punch is one consumer of the cache, not its owner, and
			// pulling all of UnrealCanvasBridge (WebBrowser, Python, MRQ, OpenCV) into an
			// editor that needs none of it was the wrong direction for a dependency.
			"UnrealCanvasAssetCache",
			// The MRG render half. It lives in its own module for the same reason UnrealCanvasAssetCache
			// does, in the other direction: the Canvas node editor needs the identical render and taking a dependency
			// on UnrealCanvasBridge to get it would pull Python, WebBrowser, OpenCV and
			// AIAssistant into an editor that wants none of them.
			"UnrealCanvasRender",
				"UnrealCanvasClient",
			"EditorSubsystem",
			// FToolkitManager: whether a shared asset editor closed or kept itself open (WindowShare).
			"EditorFramework",
			// FScopedDisableValidateOnSave around the cache's import saves.
			"DataValidation",
			"ApplicationCore",
			"AsyncFunctionResult",
			"BlueprintGraph",
			"CoreUObject",
			"DeveloperSettings",
			"EditorViewport",
			"Engine",
			"Projects",
			"ImageCore",
			"ImageWrapper",
			"InputCore",
			"Json",
			"JsonUtilities",
			"ModelContextProtocol",
			"ModelContextProtocolEngine",
			"MCPClientToolset",
			"MCPClientToolsetEditor",
			"ToolsetRegistry",
			"ToolsetRegistryEditor",
			"CinematicCamera",
			"LevelSequence",
			"LevelSequenceEditor",
			"MovieRenderPipelineCore",
			"MovieRenderPipelineRenderPasses",
			"MovieScene",
			"MovieSceneTracks",
			"Sequencer",
			"LevelSnapshots",
			"MovieRenderPipelineEditor",
			"Networking",
			"Slate",
			"SlateCore",
			"Sockets",
			"ToolMenus",
			"LevelEditor",
			"AssetProvenance", // attaches the provenance of the file a tool imports to the assets it makes
			"AssetRegistry",
			"AssetTools",
			"ContentBrowser",
			"PropertyEditor",
			"Settings",
			"UnrealEd",
			"InterchangeCore",
			"InterchangeEngine",
			"InterchangePipelines",
			"GLTFExporter",
			"GeometryCore",
			"GeometryFramework",
			"GeometryScriptingCore",
			"ModelingComponents",
			"MaterialEditor",
			"WebBrowser",
			"WorkspaceMenuStructure",
			"UnrealCanvasAnnotationsCapture",
			"Renderer",
			"RenderCore",
			"RHI",
			"Serialization",
			"MediaUtils",
			// UMediaPlayer / UMediaTexture for the hole punch's 2D media tier
			// (SUnrealCanvasHolePunchMedia), which plays a dropped video natively
			// instead of waiting on the WebM proxy CEF needs.
			"MediaAssets",
			// UMediaSoundComponent is a USynthComponent: the punch's video sound.
			"AudioMixer",
			// Asks Electra's decoder registry which codecs the punch can play
			// (UUnrealCanvasHolePunchBinding::GetVideoDecoders): a Linux editor built
			// without libav has no H.264 decoder.
			"ElectraCodecFactory",
			"ElectraBase",
			// Background TMV transcodes of punched videos (FUnrealCanvasPunchTmvCache), so
			// scrubbing a long-GOP source stops costing a player seek per frame.
			// TmvMedia is off by default. This plugin's own descriptor,
			// UnrealCanvasBridge.uplugin, lists it under
			// "Plugins", so it is on wherever UnrealCanvasBridge loads. The runtime still checks for its APV encoder, a separate module.
			"TmvMedia",
			"HTTP",
			// Needed to ask whether this process actually bound the configured MCP port
			// before adopting it, instead of relocating the server.
			"HTTPServer",
			"AIAssistant",
			"AIAssistantEditor",
		});

		// GPU texture sharing between Unreal processes on one machine: the viewport stream publishes its frames
		// (FUnrealCanvasViewportSharedOutput) and the punch's live tier draws them. SharedMemoryMedia builds for Win64, Linux
		// and Mac only; elsewhere neither is offered.
		bool bSharedMemoryMedia = (Target.Platform == UnrealTargetPlatform.Win64 && Target.Architecture != UnrealArch.Arm64)
			|| Target.Platform == UnrealTargetPlatform.Linux
			|| Target.Platform == UnrealTargetPlatform.Mac;
		if (bSharedMemoryMedia)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "MediaIOCore", "SharedMemoryMedia" });
		}
		PrivateDefinitions.Add("WITH_UNREALCANVAS_SHARED_MEMORY_MEDIA=" + (bSharedMemoryMedia ? "1" : "0"));

		// Audio-only media jobs decode with the TMV transcoder's Media Foundation reader, which only Windows has.
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PrivateDependencyModuleNames.Add("TmvMediaWmf");
		}

		// SHA-256 of artifact bytes (UUnrealCanvasAssetConversionCache::ArtifactHashMatches).
		// FPlatformMisc::GetSHA256Signature has no desktop implementation.
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");

		AddServerPayloadRuntimeDependencies();
	}

	/**
	 * An installed build copies from a plugin's Binaries/ only what a build produced or a module lists here,
	 * and no plugin Scripts/ at all. The installer reads the server payload from Binaries/ by these names,
	 * which match ExternalNames in UnrealCanvasExternalNames.h and the zips the server's release pipeline publishes.
	 */
	private void AddServerPayloadRuntimeDependencies()
	{
		RuntimeDependencies.Add("$(PluginDir)/Binaries/unrealcanvas-bootstrap.py");
		RuntimeDependencies.Add("$(PluginDir)/Scripts/...");

		// UBT keeps a listed path that has no wildcard whether or not the file is there, and the installed
		// build's copy then fails on it, so the manifest and zip are listed only once they are submitted.
		string ServerZipName = null;
		if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Architecture != UnrealArch.Arm64)
		{
			ServerZipName = "unrealcanvas-server-windows-x64.zip";
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			ServerZipName = "unrealcanvas-server-macos-arm64.zip";
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux && Target.Architecture == UnrealArch.X64)
		{
			ServerZipName = "unrealcanvas-server-linux-x64.zip";
		}

		string BinariesDir = Path.Combine(PluginDirectory, "Binaries");
		foreach (string FileName in new string[] { "merlin-release.json", ServerZipName })
		{
			if (FileName != null && File.Exists(Path.Combine(BinariesDir, FileName)))
			{
				RuntimeDependencies.Add("$(PluginDir)/Binaries/" + FileName);
			}
		}
	}
}
