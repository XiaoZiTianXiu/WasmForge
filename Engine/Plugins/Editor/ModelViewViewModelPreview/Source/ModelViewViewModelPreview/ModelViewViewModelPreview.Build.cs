// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModelViewViewModelPreview : ModuleRules
{
	public ModelViewViewModelPreview(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddRange(
			new string[]
			{
				"UMGWidgetPreview",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AdvancedWidgets",
				"ApplicationCore",
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"FieldNotification",
				"Json",
				"InputCore",
				"MessageLog",
				"ModelViewViewModel",
				"ModelViewViewModelBlueprint",
				"Projects",
				"Slate",
				"SlateCore",
				"UMG",
				"UMGWidgetPreview",
			});
	}
}
