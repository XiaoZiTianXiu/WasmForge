// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class RTSPMedia : ModuleRules
{
	public RTSPMedia(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bRequiresPlatformSDK = true;
		
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"MediaAssets"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"ElectraBase",
			"ElectraDecoders",
			"ElectraCodecFactory",
			"ElectraSamples",
			"Engine",
			"Media",
			"MediaIOCore",
			"MediaUtils",
			"Networking",
			"RenderCore",
			"RHI",
			"Slate",
			"SlateCore",
			"Sockets",
			"TimeManagement"
		});

		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Apple))
		{
			PublicFrameworks.Add("CoreVideo");
		}
	}
}