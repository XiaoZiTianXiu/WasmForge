// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class NiagaraSimCaching : ModuleRules
	{
        public NiagaraSimCaching(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new[]
				{
					"Core",
					"CoreUObject",
                    "Engine",
                    "EngineSettings",
                    "RenderCore",
                    "RHI",
					"Niagara",
					"MovieScene",
					"MovieSceneTracks",
					"LevelSequence", 
				});

			if(Target.bBuildEditor)
            {
				// Slate/Editor extensions
				PublicDependencyModuleNames.AddRange(
					new[]
					{
						"UnrealEd",
						"SlateCore",
						"Slate",
						"TakeRecorder"
					});
            }
		}
	}
}
