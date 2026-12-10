// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class SteamShared : ModuleRules
{
	public SteamShared(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDefinitions.Add("STEAMSHARED_PACKAGE=1");

		// Check if the Steam SDK exists.
		if (Directory.Exists(Target.UEThirdPartySourceDirectory + "Steamworks/"))
        {
            PublicDefinitions.Add("STEAM_SDK_INSTALLED");
        }
	
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core", 
				"Sockets"
            }
		);

		AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
	}
}