// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class GPUReshapeNative : ModuleRules
{
	public GPUReshapeNative(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		string GPUReshapeRoot = Path.Combine(ModuleDirectory, "Source");

		PublicSystemIncludePaths.AddRange(new[]
		{
			Path.Combine(GPUReshapeRoot, "Services", "Loader", "Include"),
			Path.Combine(GPUReshapeRoot, "Backends", "DX12", "Layer", "Include"),
			Path.Combine(GPUReshapeRoot, "Backends", "Vulkan", "Layer", "Include")
		});
	}
}
