// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class LiveCodingToolsetTests : ModuleRules
	{
		public LiveCodingToolsetTests(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"CQTest",
				"Engine",
				"LiveCodingToolset",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UnrealEd",
			});
		}
	}
}
