// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PlainPropsUObject : ModuleRules
{
	public PlainPropsUObject(ReadOnlyTargetRules Target) : base(Target)
	{
		bDisableStaticAnalysis = true;
		bValidateInternalApi = false; // for UE_INTERNAL FLinkerLoad::ResolveResource access

		CppStandard = CppStandardVersion.Cpp20;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"CorePreciseFP",
				"JsonObjectGraph",	// for UE::JsonObjectGraph::Stringify for debugging
				"PlainProps"
		});
	}
}
