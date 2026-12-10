// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class OpusAudioDecoder : ModuleRules
{
    public OpusAudioDecoder(ReadOnlyTargetRules Target) : base(Target)
    {
        ShortName = "OpusAudioDecoder";

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine"
            }
        );
        
        AddEngineThirdPartyPrivateStaticDependencies(Target,
	        "UEOgg",
	        "libOpus"
        );        

	    PublicDefinitions.Add("WITH_OPUS=1");
    }
}
