// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AndroidLocalNotification : ModuleRules
{
	public AndroidLocalNotification(ReadOnlyTargetRules Target) : base(Target)
	{
		BinariesSubFolder = "Android";

		PublicIncludePathModuleNames.AddRange(new string[]
		{
			"AndroidLocalNotification",
			"Engine",
		});

        PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
            "Launch"
		});
	}
}
