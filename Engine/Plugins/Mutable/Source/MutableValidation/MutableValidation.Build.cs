// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	/// <summary>
	/// Module designed to serve as the home for all validation systems running in the engine. 
	/// </summary>
	public class MutableValidation : ModuleRules
	{
		public MutableValidation(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "MuV";

			DefaultBuildSettings = BuildSettingsVersion.Latest;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Settings",
					"Engine",
					"MutableRuntime",
					"RHI",
					"RenderCore"
				});
			
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"UnrealEd",
					
					"DataValidation",
					"CustomizableObject", 
					"CustomizableObjectEditor", 
					"MutableTools",
				}
			);
		}
	}
}