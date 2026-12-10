// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealCanvasAssetCache : ModuleRules
{
	public UnrealCanvasAssetCache(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The splat conversion kind links the GaussianSplat plugin directly, so the
		// splat kind and the transient splat import compile only where the plugin
		// exists. UNREALCANVAS_HAS_GSPLAT gates them.
		//
		// Where they compile, this module's DLL imports GaussianSplat's, so it loads
		// only where that plugin is mounted.
		//
		// UnrealCanvasBridge runs the same probe for its own splat display code. Two
		// copies of a four-line existence check, deliberately: making this one
		// public and deleting the other would leave UnrealCanvasBridge's compile
		// depending on a macro defined by a module it merely links, and the
		// duplicate disappears on its own when the hole punch is retired -- a
		// pure-Slate UI has nothing for it to do.
		bool bHasGaussianSplat = System.IO.Directory.Exists(
			System.IO.Path.Combine(EngineDirectory, "Plugins", "GaussianSplat"));
		PrivateDefinitions.Add("UNREALCANVAS_HAS_GSPLAT=" + (bHasGaussianSplat ? "1" : "0"));
		if (bHasGaussianSplat)
		{
			PrivateDependencyModuleNames.Add("GaussianSplat");
		}

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			// UUnrealCanvasAssetConversionCache is a UEditorSubsystem, and that is in the
			// public header every consumer includes.
			"EditorSubsystem",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// The importers: UAssetImportTask through IAssetTools::ImportAssetTasks,
			// plus GEditor's EditorAssetSubsystem for the promotion pass.
			"AssetTools",
			"UnrealEd",
			"AssetRegistry",
			// entry.json -- the filesystem IS the cache index.
			"Json",
			// Promotion's center-at-ground moves vertices through MeshDescription.
			"MeshDescription",
			"StaticMeshDescription",
			// FScopedDisableValidateOnSave around the cache's import saves.
			"DataValidation",
			// Substrate::IsSubstrateEnabled picks the mesh recipe's variant.
			"RenderCore",
			// The converter waits for its derived-data writes before it answers a job.
			"DerivedDataCache",
		});

		// SHA-256 of artifact bytes (UUnrealCanvasAssetConversionCache::ArtifactHashMatches).
		// FPlatformMisc::GetSHA256Signature has no desktop implementation.
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");

		// UnrealCanvasExternalNames.h: header-only constants, so no link dependency.
		PrivateIncludePathModuleNames.Add("UnrealCanvasClient");
	}
}
