// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using System;
using System.IO;
using UnrealBuildTool;

public class EOSOverlayInputProvider : ModuleRules
{
	public EOSOverlayInputProvider(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.CPlusPlus;

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",				
				"EOSSDK",
				"EOSShared",
				"InputCore",
				"SlateCore",
				"Slate"
			}
		);
	}
}
