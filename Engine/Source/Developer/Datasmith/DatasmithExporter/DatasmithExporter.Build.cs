// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class DatasmithExporter : ModuleRules
	{
		public DatasmithExporter(ReadOnlyTargetRules Target)
			: base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"DatasmithCore",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ApplicationCore",
					"CoreUObject",
					"DirectLink",
					"FreeImage",
					"MeshDescription",
					"MessagingCommon",
					"Projects",
					"RawMesh",
					"StaticMeshDescription",
					"Slate",
					"InputCore",
					"SlateCore",
					"StandaloneRenderer",
				}
			);

			PrivateIncludePathModuleNames.Add("Launch");

			// PrecompileForTargets = PrecompileTargetsType.Any;
		}
	}
}