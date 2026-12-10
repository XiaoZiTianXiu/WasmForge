// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeTests : ModuleRules
	{
		public InterchangeTests(ReadOnlyTargetRules Target) : base(Target)
		{
            PublicDependencyModuleNames.AddRange(
				new string[]
				{
                    "Core",
					"CoreUObject",
					"Engine",
					"Json",
					"JsonUtilities"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"InterchangePipelines",
					"InterchangeCore",
					"InterchangeDispatcher",
					"InterchangeEngine",
					"LevelSequence",
					"MeshDescription",
					"MovieScene",
					"StaticMeshDescription",
					"SkeletalMeshDescription",
					"UnrealEd",
					"VariantManagerContent",
					"FunctionalTesting",
					"LevelEditor"
				}
			);
		}
    }
}
