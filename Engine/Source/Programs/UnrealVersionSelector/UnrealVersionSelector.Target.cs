// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.Collections.Generic;

public class UnrealVersionSelectorTarget : TargetRules
{
	public UnrealVersionSelectorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		LinkType = TargetLinkType.Monolithic;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		LaunchModuleName = "UnrealVersionSelector";
		
		bBuildDeveloperTools = false;

		bool bUsingSlate = (Target.Platform == UnrealTargetPlatform.Linux);

		if (bUsingSlate && bBuildEditor)
		{
			ExtraModuleNames.Add("EditorStyle");
		}

		bCompileICU = false;
		// Editor-only data, however, is needed
		bBuildWithEditorOnlyData = bUsingSlate;

		// Currently this app is not linking against the engine, so we'll compile out references from Core to the rest of the engine
		bCompileAgainstEngine = false;
		bCompileAgainstCoreUObject = bUsingSlate;
	}
}
