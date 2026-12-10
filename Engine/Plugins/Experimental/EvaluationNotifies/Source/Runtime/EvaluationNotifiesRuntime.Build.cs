// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class EvaluationNotifiesRuntime : ModuleRules
	{
		public EvaluationNotifiesRuntime(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePaths.Add(Path.Combine(EngineDirectory,"Source/ThirdParty/AHEasing/AHEasing-1.3.2"));
			
			PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimationCore",
                "AnimGraphRuntime",
                "Core",
                "CoreUObject",
                "Engine",
                "AnimationWarpingRuntime",
                "RigVM",
                "UAF",
				"UAFAnimGraph", 
            });
		}
	}
}
