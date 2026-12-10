// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class LiveLinkFaceSourceEditor : ModuleRules
{
	public LiveLinkFaceSourceEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] {
		});
			
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"LiveLinkInterface",
			"Slate",
			"SlateCore",
			"InputCore",
			"Sockets",
			"LiveLinkFaceSource",
			"LiveLinkFaceDiscovery",
			"CaptureProtocolStack",
			"CaptureUtils"
		});
	}
}
