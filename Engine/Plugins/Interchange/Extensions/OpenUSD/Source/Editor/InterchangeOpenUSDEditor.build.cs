// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class InterchangeOpenUSDEditor : ModuleRules
	{
		public InterchangeOpenUSDEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"InputCore",			// For EKeys
					"InterchangeEditor",
					"InterchangeEngine",	// For UInterchangeManager::GetInterchangeManager
					"InterchangeOpenUSDImport",
					"Slate",
					"SlateCore",
					"UnrealEd",				// For FScopedTransaction
					"UnrealUSDWrapper",		// UnrealIdentifiers in the USD translator settings customization
					"USDClasses"			// For USDProjectSettings and render context
				}
			);
		}
	}
}