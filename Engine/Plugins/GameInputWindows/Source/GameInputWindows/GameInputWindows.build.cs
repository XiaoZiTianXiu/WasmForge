// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace UnrealBuildTool.Rules
{
	public class GameInputWindows : ModuleRules
	{
		public GameInputWindows(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
                    "ApplicationCore",
                    "Engine",
                    "InputCore",
                    "InputDevice",				
                    "CoreUObject",
                    "DeveloperSettings",
					"GameInputBase",
				}
			);
		}
	}
}