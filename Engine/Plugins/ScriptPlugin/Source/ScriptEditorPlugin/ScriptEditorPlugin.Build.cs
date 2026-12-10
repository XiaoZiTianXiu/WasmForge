// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ScriptEditorPlugin : ModuleRules
	{
		public ScriptEditorPlugin(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"InputCore",
					"EditorFramework",
					"UnrealEd",
					"AssetTools",
					"ScriptPlugin",
					"ClassViewer",
					"KismetCompiler",
					"Kismet",
					"BlueprintGraph"
					// ... add other public dependencies that you statically link with here ...
				}
				);
		}
	}
}
