// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class CaptureManagerEditor : ModuleRules
{
	public CaptureManagerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"EditorStyle"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"InputCore",
			"LiveLinkDevice",
			"LiveLinkEditor",
			"LiveLinkCapabilities",
			"LiveLinkHub",
			"Slate",
			"SlateCore",
			"ToolWidgets",
			"WorkspaceMenuStructure",
			"ContentBrowser",
			"UnrealEd",
			"Engine",
			"CaptureUtils",
			"CaptureManagerTakeMetadata",
			"CaptureManagerStyle",
			"OutputLog",			
			"CaptureDataCore",
			"CaptureManagerSettings",
			"ImageCore",
			"NamingTokens",
			"Projects",
			"Settings",
			"CaptureManagerUnrealEndpoint",
			"CaptureDataConverter"
		});
	}
}
