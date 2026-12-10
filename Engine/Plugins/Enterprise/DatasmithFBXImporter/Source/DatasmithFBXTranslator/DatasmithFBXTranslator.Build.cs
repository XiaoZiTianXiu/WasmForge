// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class DatasmithFBXTranslator : ModuleRules
	{
		public DatasmithFBXTranslator(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DatasmithCore",
					"EditorFramework",
					"Engine",
					"LevelSequence",
					"MeshDescription",
					"StaticMeshDescription",
					"UnrealEd", // For UnFbx
				}
			);
			AddEngineThirdPartyPrivateStaticDependencies(Target,
				"FBX"
			);
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"DatasmithContent",
					"DatasmithTranslator"
				}
			);
		}
	}
}
