// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
	public class UATHelper : ModuleRules
	{
		public UATHelper(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"InputCore",
					"Slate",
					"SlateCore",
					"GameProjectGeneration",
					"EditorFramework",
					"UnrealEd",
					"Analytics",
					"OutputLog",
					"Json"
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[] {
					"MessageLog",
				}
			);
		}
	}
}
