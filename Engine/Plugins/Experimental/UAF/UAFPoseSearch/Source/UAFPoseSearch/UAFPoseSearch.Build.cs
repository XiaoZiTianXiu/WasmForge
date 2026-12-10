// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFPoseSearch : ModuleRules
	{
		public UAFPoseSearch(ReadOnlyTargetRules Target) : base(Target)
		{
			bAllowUETypesInNamespaces = true;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Chooser",
					"Core",
					"CoreUObject",
					"Engine",
					"EvaluationNotifiesRuntime",
					"HierarchyTableAnimationRuntime",
					"HierarchyTableRuntime",
					"PoseSearch",
					"RigVM",
					"UAF",
					"UAFAnimGraph",
					"UAFAnimNode",
					"UAFMirroring"
				}
			);
		}
	}
}