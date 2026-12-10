// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ContentBrowserAliasDataSource : ModuleRules
	{
		public ContentBrowserAliasDataSource(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "CBADS";

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"AssetRegistry",
					"Core",
					"CoreUObject",
					"ContentBrowserAssetDataSource",
					"ContentBrowserData"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetTools",
					"Engine"
				}
			);

			// This module needs AutoRTFM so disable the auto disable since its in a plugin.
			// The call to the delegate `OnObjectPropertyChanged` calls into here.
			bDisableAutoRTFMInstrumentation = false;
		}
	}
}
