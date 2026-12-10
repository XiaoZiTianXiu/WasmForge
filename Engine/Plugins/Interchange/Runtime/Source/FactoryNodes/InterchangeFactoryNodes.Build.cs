// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class InterchangeFactoryNodes : ModuleRules
	{
		public InterchangeFactoryNodes(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"CinematicCamera",
					"Core",
					"CoreUObject",
					"Engine",
					"InterchangeCommon",
					"InterchangeCore",
					"InterchangeEngine",
					"InterchangeNodes",
					"TextureUtilitiesCommon",
					"VariantManagerContent",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"HairStrandsCore",
					"GeometryCache",
					"LevelSequence",
				}
			);
		}
	}
}
