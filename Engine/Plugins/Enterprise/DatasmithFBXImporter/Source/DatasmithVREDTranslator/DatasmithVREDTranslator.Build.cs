// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System;
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class DatasmithVREDTranslator : ModuleRules
	{
		public DatasmithVREDTranslator(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DatasmithCore",
					"EditorFramework",
					"Engine",
					"FBX",
					"LevelSequence",
					"MeshDescription",
					"UnrealEd",
					"XmlParser",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"DatasmithContent",
					"DatasmithFBXTranslator",
					"DatasmithTranslator",
				}
			);

			//TODO: set this false by default and add option to turn this on for development
			PrivateDefinitions.Add("WITH_VRED_DEBUG_CODE=1");
		}
	}
}
