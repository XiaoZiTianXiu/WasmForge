// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.IO;
using UnrealBuildBase;
using UnrealBuildTool;

public class BreakpadSymbolEncoder : ModuleRules
{
	public BreakpadSymbolEncoder(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");

		bAddDefaultIncludePaths = false;
	}
}
