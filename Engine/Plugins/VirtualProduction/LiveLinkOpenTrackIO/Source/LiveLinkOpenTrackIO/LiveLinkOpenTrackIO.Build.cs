// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LiveLinkOpenTrackIO : ModuleRules
{
	public LiveLinkOpenTrackIO(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"LiveLinkInterface",
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"Cbor",
				"CoreUObject",
				"Engine",
				"Json",
				"JsonUtilities",
				"LiveLinkLens",
				"Projects",
				"Networking",
				"Sockets",
				"Slate",
				"SlateCore",
				"Serialization"
			}
			);
	}
}
