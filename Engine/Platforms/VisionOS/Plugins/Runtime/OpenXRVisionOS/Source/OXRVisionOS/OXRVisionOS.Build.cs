// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class OXRVisionOS : ModuleRules
	{
        public OXRVisionOS(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"RenderCore",
				"RHI",
				"MetalRHI",
				"OpenXR",
				"OpenXRHMD",
				"OXRVisionOSSettings",
			});
			
			PublicWeakFrameworks.Add("Metal");
			PublicWeakFrameworks.Add("ARKit");		
			PrivateIncludePathModuleNames.Add("OpenXRHMD");
		}
	}
}
