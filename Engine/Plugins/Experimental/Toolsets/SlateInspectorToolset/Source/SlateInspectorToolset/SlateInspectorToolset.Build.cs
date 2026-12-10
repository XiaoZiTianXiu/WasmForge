// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class SlateInspectorToolset : ModuleRules
	{
		public SlateInspectorToolset(ReadOnlyTargetRules Target) : base(Target)
		{
			// SlateInspectorToolsetInputScope.cpp calls into FMacApplication, whose headers include Cocoa.
			if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				bRequiresPlatformSDK = true;
			}

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"ToolsetCore",
					"ToolsetRegistry",
					"ToolsetRegistryEditor",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ApplicationCore",
					"Core",
					"CoreUObject",
					"EditorSubsystem",
					"Engine",
					"ImageWrapper",
					"InputCore",
					"Slate",
					"SlateCore",
					"UnrealEd",
					"WidgetHelper",
				}
			);
		}
	}
}
