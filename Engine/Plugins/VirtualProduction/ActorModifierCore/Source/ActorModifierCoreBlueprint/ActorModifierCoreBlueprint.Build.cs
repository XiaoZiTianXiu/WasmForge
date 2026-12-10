// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ActorModifierCoreBlueprint : ModuleRules
{
    public ActorModifierCoreBlueprint(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
        
        PublicDependencyModuleNames.AddRange(
	        new string[]
	        {
		        "BlueprintGraph",
		        "Core",
		        "CoreUObject",
		        "Engine",
		        "SlateCore"
	        }
        );
        
        PrivateDependencyModuleNames.AddRange(
	        new string[]
	        {
		        "ActorModifierCore"
	        }
        );
    }
}