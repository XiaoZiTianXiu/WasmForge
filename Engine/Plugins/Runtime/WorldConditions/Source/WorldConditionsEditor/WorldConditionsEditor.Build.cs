// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class WorldConditionsEditor : ModuleRules
	{
		public WorldConditionsEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicIncludePaths.AddRange(
				new string[] {
				}
			);

			PublicDependencyModuleNames.AddRange(
				new [] {
					"Core",
					"CoreUObject",
					"Engine",
					"InputCore",
					"PropertyEditor",
					"SlateCore",
					"Slate",
					"WorldConditions",
					"UnrealEd",
					"EditorSubsystem",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new [] {
					"RenderCore",
					"ApplicationCore",
					"StructUtilsEditor",
				}
			);
		}

	}
}
