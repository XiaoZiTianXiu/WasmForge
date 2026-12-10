// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UAFMirroringUncookedOnly : ModuleRules
{
    public UAFMirroringUncookedOnly(ReadOnlyTargetRules Target) : base(Target)
    {
	    PrivateDependencyModuleNames.AddRange(
		    new string[]
		    {
			    "Core",
			    "CoreUObject",
			    "AnimationCore",
			    "Engine",
			    "UAF",
			    "UAFUncookedOnly",
			    "UAFAnimGraph",
			    "UAFAnimGraphUncookedOnly",
			    "UAFMirroring",
				    "UAFAnimNode",
			    "RigVMDeveloper",
			    "RigVM",
			    "Slate",
			    "SlateCore",
		    }
	    );
    }
}