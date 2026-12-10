// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class OnlineSubsystem : ModuleRules
{
	public OnlineSubsystem(ReadOnlyTargetRules Target) : base(Target)
    {
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Required for Test cpp files in OnlineSubsystemMcp
		PublicIncludePaths.Add(Path.Join(ModuleDirectory, "Test"));
		
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Json",
				"CoreOnline",
				"OnlineBase",
				"SignalProcessing"
			}
		);

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"CoreOnline",
			}
		);

		PublicDefinitions.Add("ONLINESUBSYSTEM_PACKAGE=1");
		PublicDefinitions.Add("DEBUG_LAN_BEACON=0");

		// OnlineSubsystem cannot depend on Engine!
		PrivateDependencyModuleNames.AddRange(
			new string[] { 
				"Core",
				"CoreUObject",
				"JsonUtilities",
			}
		);
	}
}
