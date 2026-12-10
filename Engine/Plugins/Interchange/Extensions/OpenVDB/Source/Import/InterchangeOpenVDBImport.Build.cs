// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeOpenVDBImport : ModuleRules
	{
		public InterchangeOpenVDBImport(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"InterchangeCore", 		// For UInterchangeBaseNode, base translator
					"InterchangeImport", 	// For the translator settings, pipeline interface, etc.
					"InterchangeNodes", 	// For the actual volume nodes
					"InterchangeEngine", 	// For UInterchangeManager::GetInterchangeManager
					"SparseVolumeTexture",	// For the legacy OpenVDB importer reference, that actually uses the OpenVDB SDK
				}
			);
		}
	}
}
