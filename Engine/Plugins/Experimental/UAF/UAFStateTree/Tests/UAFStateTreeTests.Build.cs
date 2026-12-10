// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UAFStateTreeTests : TestModuleRules
{
	public UAFStateTreeTests(ReadOnlyTargetRules Target) : base(Target, true)
	{
		bAllowUETypesInNamespaces = true;
		
		PrivateIncludePaths.AddRange(
			new string[] {
				System.IO.Path.Combine(PluginDirectory, "Source/UAFStateTree/Private"),
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"UAF",
				"UAFAnimGraph",
				"UAFAnimNode",
				"UAFStateTree",
				"StateTreeModule"
			}
		);
	}
}