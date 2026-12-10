// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanConfig : ModuleRules
{
	public MetaHumanConfig(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Projects",
			"Slate",
			"SlateCore",
			"PlatformCrypto",
			"PlatformCryptoContext",
			"PlatformCryptoTypes",
			"MetaHumanCaptureData",
			"MeshTrackerInterface",
			"MetaHumanCore",
			"Engine",
			"RigLogicModule",
			"CaptureDataCore",
			"MetaHumanCoreTech",
		});
		
		if (Target.bBuildEditor)
        {
			PrivateDependencyModuleNames.Add("MetaHumanCoreTechLib");
		}
	}
}
