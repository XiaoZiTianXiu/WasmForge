// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

// Mimalloc 3.3.1 has not been updated with the Epic modifications yet
// Do not use in Core until this is addressed
public class mimalloc331 : ModuleRules
{
	readonly string Version = "3.3.1";

	public mimalloc331(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, Version, "include"));
		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, Version, "src"));
	}
}
