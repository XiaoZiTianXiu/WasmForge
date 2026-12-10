// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PCGToolset : ModuleRules
{
	public PCGToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"PCG",
				"PCGEditor",
				"ToolsetRegistry"
			}
			);

		PrivateDependencyModuleNames.Add("UnrealEd");

		// Agents read linked skill documents directly from disk, so preserve them as loose files.
		RuntimeDependencies.Add("$(EngineDir)/Plugins/PCG/Skills/...", StagedFileType.NonUFS);
	}
}
