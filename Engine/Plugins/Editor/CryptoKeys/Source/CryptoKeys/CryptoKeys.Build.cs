// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CryptoKeys : ModuleRules
{
	public CryptoKeys(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"CoreUObject",
				"ApplicationCore",
				"Engine",
				"EditorFramework",
				"UnrealEd",
				"CryptoKeysOpenSSL",
				"Slate",
				"SlateCore",
				"GameProjectGeneration",
				"DeveloperToolSettings"
		});
	}
}
