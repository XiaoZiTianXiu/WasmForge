// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ConcertClientSharedSlate : ModuleRules
	{
		public ConcertClientSharedSlate(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					// Engine
					"Core",
					"CoreUObject",
					"Engine",
					"Slate",
					"SlateCore",
					"EditorStyle",
					
					// Concert
					"ConcertSharedSlate",
					"ConcertSyncClient",
				}
			);
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					// Engine
					"AssetDefinition",
					"AssetRegistry", 
					"EditorWidgets",
					"InputCore",
					"Projects",
					"Slate",
					"SlateCore",
					"SubobjectDataInterface",
					"ToolMenus",
					"ToolWidgets",
					"UnrealEd", 
					
					// Concert
					"Concert",
					"ConcertClient",
					"ConcertSyncCore",
					"ConcertTransport", // For LogConcert
				}
			);

			ShortName = "ConClShrSlt";
		}
	}
}
