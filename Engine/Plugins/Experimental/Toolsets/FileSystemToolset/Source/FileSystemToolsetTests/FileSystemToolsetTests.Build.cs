// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class FileSystemToolsetTests : ModuleRules
{
	public FileSystemToolsetTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateIncludePaths.Add(System.IO.Path.Combine(GetModuleDirectory("FileSystemToolset"), "Private"));

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetTools",
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"DevHttp",
				"Json",
				"JsonUtilities",
				"Engine",
				"FileSystemToolset",
				"Projects",
				"Sockets",
				"ToolsetCore",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UnrealEd",
			}
		);
	}
}
