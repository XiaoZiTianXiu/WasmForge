// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class MassAIBehaviorEditor : ModuleRules
	{
		public MassAIBehaviorEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicIncludePaths.AddRange(
			new string[] {
			}
			);

			PublicDependencyModuleNames.AddRange(
			new string[] {
			}
			);

			PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AIModule",
				"AppFramework",
				"Core",
				"EditorSubsystem",
				"CoreUObject",
				"Engine",
				"InputCore",
				"PropertyEditor",
				"MassAIBehavior",
				"MassCore",
				"MassEntity",
				"Slate",
				"SlateCore",
				"UnrealEd",
			}
			);
		}

	}
}
