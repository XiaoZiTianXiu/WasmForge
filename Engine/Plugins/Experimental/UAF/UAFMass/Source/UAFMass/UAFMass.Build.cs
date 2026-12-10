// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UAFMass : ModuleRules
{
	public UAFMass(ReadOnlyTargetRules Target) : base(Target)
	{

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"UAF",
				"MassCommon"
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"RigVM",
				"Engine",
				"MassSpawner",
				"MassSimulation",
				"MassCore",
				"MassEntity",
				"MassCharacterTrajectory"
			}
			);

		SetupGameplayDebuggerSupport(Target);
	}
}
