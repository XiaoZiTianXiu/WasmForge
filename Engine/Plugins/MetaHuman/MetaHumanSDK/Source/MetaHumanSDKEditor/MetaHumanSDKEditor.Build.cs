// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanSDKEditor : ModuleRules
{
	public MetaHumanSDKEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[]
			{
				// ... add public include paths required here ...
			}
		);


		PrivateIncludePaths.AddRange(
			new string[]
			{
				// ... add other private include paths required here ...
			}
		);


		PublicDependencyModuleNames.AddRange(
			new[]
			{
				"Core",
				"Engine",
				"MetaHumanSDKRuntime"
				// ... add other public dependencies that you statically link with here ...
			}
		);


		PrivateDependencyModuleNames.AddRange(
			new[]
			{
				"AssetDefinition",
				"ApplicationCore",
				"BlueprintGraph",
				"ContentBrowser",
				"ControlRig",
				"ControlRigDeveloper",
				"CoreUObject",
				"DerivedDataCache",
				"EditorScriptingUtilities",
				"FileUtilities",
				"GeometryCore",
				"HTTP",
				"HairStrandsCore",
				"InputCore",
				"Json",
				"JsonUtilities",
				"MeshDescription",
				"StaticMeshDescription",
				"Projects",
				"RenderCore",
				"RigLogicModule",
				"RigLogicDeveloper",
				"RigVMDeveloper",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"ToolWidgets",
				"UnrealEd"
			}
		);


		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
		);

		// for MH cloud service request compression
		AddEngineThirdPartyPrivateStaticDependencies(Target, "zlib");
		// for MH cloud service request format
		AddEngineThirdPartyPrivateStaticDependencies(Target, "Protobuf");

		if (Target.bCompileAgainstEditor)
			// for authentication
			PrivateDependencyModuleNames.AddRange(
				new[]
				{
					"EOSSDK",
					"EOSShared"
				}
			);
	}
}