// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GeneSplicerModule : ModuleRules
	{
		public GeneSplicerModule(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"RigLogicModule",
					"Projects"
				} 
			);

			if (Target.Type == TargetType.Editor)
			{
				PublicDependencyModuleNames.Add("UnrealEd");
				PublicDependencyModuleNames.Add("MessageLog");
			}

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"RigLogicModule",
					"RigLogicLib",
					"GeneSplicerLib"
				}
			 );
		}
	}
}
