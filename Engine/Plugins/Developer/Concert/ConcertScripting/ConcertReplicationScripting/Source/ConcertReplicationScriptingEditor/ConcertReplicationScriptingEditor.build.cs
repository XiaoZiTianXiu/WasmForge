// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ConcertReplicationScriptingEditor : ModuleRules
	{
		public ConcertReplicationScriptingEditor(ReadOnlyTargetRules Target) : base(Target)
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
					
					// Concert
					"ConcertReplicationScripting",
					"ConcertSyncCore"
				}
			);
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					// Engine
					"InputCore",
					"Slate",
					"SlateCore",
					"PropertyEditor",
					"UnrealEd", 
					
					// Concert
					"ConcertTransport", // For LogConcert
					"ConcertSharedSlate"
				}
			);
            
			// Hacky but we decided to keep it like this to avoid exceeding the 200 character path limit
			ShortName = "CSE";
		}
	}
}
