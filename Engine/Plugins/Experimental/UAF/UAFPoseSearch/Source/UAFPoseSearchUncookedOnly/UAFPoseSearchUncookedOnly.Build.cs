// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class UAFPoseSearchUncookedOnly : ModuleRules
	{
		public UAFPoseSearchUncookedOnly(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"UAF",
					"UAFUncookedOnly",
					"UAFAnimGraph",
					"UAFAnimGraphUncookedOnly",
					"PoseSearch",
					"UAFPoseSearch",
					"RigVMDeveloper",
					"RigVM",
					"Slate",
					"SlateCore", 
					"RewindDebuggerInterface", 
					"PoseSearchEditor",
				}
			);
		}
	}
}