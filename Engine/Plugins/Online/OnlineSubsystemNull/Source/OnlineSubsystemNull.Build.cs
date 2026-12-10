// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class OnlineSubsystemNull : ModuleRules
{
	public OnlineSubsystemNull(ReadOnlyTargetRules Target) : base(Target)
    {
		PrivateDefinitions.Add("ONLINESUBSYSTEMNULL_PACKAGE=1");
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;


        if (Target.bCompileAgainstEngine)
        {
            PrivateDependencyModuleNames.AddRange(
                new string[] {
                    "Engine"
                }
            );

            PublicDependencyModuleNames.AddRange(
			   new string[] {
					"OnlineSubsystemUtils"
			   }
		   );
		}

        PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"Sockets",
				"CoreUObject",
				"OnlineBase",
				"OnlineSubsystem", 
				"Json"
			}
		);
	}
}
