// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VorbisAudioDecoder : ModuleRules
{
    public VorbisAudioDecoder(ReadOnlyTargetRules Target) : base(Target)
    {
        ShortName = "VorbisAudioDecoder";

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "Engine"
            }
        );
        
        AddEngineThirdPartyPrivateStaticDependencies(
	        Target,
		        "UEOgg",
		        "Vorbis",
		        "VorbisFile"
        );        

	    PublicDefinitions.Add("WITH_OGGVORBIS=1");
    }
}
