// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class UAFTests : TestModuleRules
{
	public UAFTests(ReadOnlyTargetRules Target) : base(Target, true)
	{
		bAllowUETypesInNamespaces = true;

		PrivateIncludePaths.AddRange(
			// Any private include paths
			new string[] {
				// Variable override types are UAF-private; tests build override collections by hand
				Path.Combine(ModuleDirectory, "..", "Source", "UAF", "Private", "Variables"),
				Path.Combine(GetModuleDirectory("UAF"), "Private"),
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			// Any private dependencies to link against
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"RigVM",
				"UAF",
				"UAFTestData",
			}
		);
	}
}