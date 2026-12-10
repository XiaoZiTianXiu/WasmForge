// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class Horde : ModuleRules
{
	public Horde(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "HTTP", "Json" });

		PrivateIncludePathModuleNames.Add("DesktopPlatform");

//		bUseUnity = false;
	}
}
