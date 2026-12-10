// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WidgetExecutor : ModuleRules
{
	public WidgetExecutor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		/*
		 * ApplicationCore is public for FModifierKeysState in the request types. ImageWrapper is public because
		 * ToolsetRegistry's FToolsetImage header, used by the Screenshot response, includes it.
		 */
		PublicDependencyModuleNames.AddRange(new[]
		{
			"ApplicationCore",
			"AsyncFunctionResult",
			"Core",
			"CoreUObject",
			"Engine",
			"ImageWrapper",
			"InputCore",
			"SlateCore",
			"ToolsetCore",
			"ToolsetRegistry",
		});

		PrivateDependencyModuleNames.AddRange(new[]
		{
			"ImageCore",
			"Json",
			"JsonUtilities",
			"Slate",
			"WidgetHelper",
		});

		// The Mac pointer path talks to Cocoa directly. See MovePlatformCursorForPointerInput.
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			bRequiresPlatformSDK = true;
		}
	}
}
