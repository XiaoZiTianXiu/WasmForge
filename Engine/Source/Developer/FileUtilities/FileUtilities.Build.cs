// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class FileUtilities : ModuleRules
{
	public FileUtilities(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] { "Core" });

		// ZipArchiveWriter.cpp compiles its libzip path under WITH_ENGINE, not just editor targets.
		if (Target.bCompileAgainstEngine || Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "libzip" });
		}
	}
}
