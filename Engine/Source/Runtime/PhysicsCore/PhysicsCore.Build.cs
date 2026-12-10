// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PhysicsCore: ModuleRules
{
	public PhysicsCore(ReadOnlyTargetRules Target) : base(Target)
	{
        PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject"
			}
		);

		PublicDependencyModuleNames.AddRange(
		   new string[] {
				"DeveloperSettings"
		   }
	   );

		SetupModulePhysicsSupport(Target);
		

		// SetupModulePhysicsSupport adds a dependency on PhysicsCore, but we are PhysicsCore!
		PublicIncludePathModuleNames.Remove("PhysicsCore");
		PublicDependencyModuleNames.Remove("PhysicsCore");

		PrivateDefinitions.Add("CHAOS_INCLUDE_LEVEL_1=1");
	}
}
