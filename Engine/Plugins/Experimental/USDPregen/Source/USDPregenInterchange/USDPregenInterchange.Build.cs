// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;

namespace UnrealBuildTool.Rules
{
	public class USDPregenInterchange : ModuleRules
	{
		public USDPregenInterchange(ReadOnlyTargetRules Target) : base(Target)
		{
			bUseRTTI = false;
			bLegalToDistributeObjectCode = true;
			bUseUnity = false;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"DeveloperSettings",
					"InterchangeCore",
					"USDPregenWrapper"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetRegistry",
					"AssetTools",
					"ContentBrowser",
					"InterchangeEngine",
					"InterchangeFactoryNodes",
					"InterchangeOpenUSDImport",
					"LevelSequence",
					"UnrealEd",
					"UnrealUSDWrapper",
					"USDUtilities",
				}
			);
		}
	}
}
