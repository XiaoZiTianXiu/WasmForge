// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ModularViewports : ModuleRules
	{
		public ModularViewports(ReadOnlyTargetRules Target) : base(Target)
		{
			bAllowUETypesInNamespaces = true;

			PublicDependencyModuleNames.AddRange([
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"Engine",
				"UMG",
			]);

			PrivateDependencyModuleNames.AddRange([
				"ApplicationCore",
				"EngineSettings",
				"InputCore",
				"RenderCore",
				"Renderer",
				"RHI",
				"Slate",
				"SlateCore",
			]);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("UnrealEd");
			}
		}
	}
}
