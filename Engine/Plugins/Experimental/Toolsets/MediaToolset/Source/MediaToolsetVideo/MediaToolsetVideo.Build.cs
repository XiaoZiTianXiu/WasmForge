// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MediaToolsetVideo : ModuleRules
{
	public MediaToolsetVideo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
		});
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"CoreUObject",
			"ImageCore",
		});
		// Public so that consumers compiling against the reader and writer headers see the same gate
		// the implementation was built with. Win64 is the only platform the Media Foundation code is
		// validated on.
		bool bWithMediaFoundation = Target.Platform == UnrealTargetPlatform.Win64;
		PublicDefinitions.Add("MEDIATOOLSET_WITH_MEDIA_FOUNDATION=" + (bWithMediaFoundation ? "1" : "0"));
		if (bWithMediaFoundation)
		{
			// mfuuid is a static GUID library with no module to delay load behind it.
			PublicDelayLoadDLLs.AddRange(new[] { "mfplat.dll", "mfreadwrite.dll", "propsys.dll" });
			PublicSystemLibraries.AddRange(new[] { "mfplat.lib", "mfreadwrite.lib", "mfuuid.lib", "propsys.lib" });
		}
	}
}
