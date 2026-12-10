// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class RazerChromaEditor : ModuleRules
	{
		public RazerChromaEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"MediaAssets",
					"UnrealEd",
					"Engine",
					"RazerChromaDevices",
					"SlateCore",
					"Slate",
					"ToolMenus",
					"Projects"
				});
			
			PrivateDependencyModuleNames.Add("RazerChromaSDK");
			
		}
	}
}