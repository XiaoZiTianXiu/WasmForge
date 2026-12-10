// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class RemoteControlProtocolWidgets : ModuleRules
{
	public RemoteControlProtocolWidgets(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"EditorStyle",
			"EditorSubsystem",
			"EditorWidgets",
			"Engine",
			"GraphEditor",
			"InputCore",
			"Projects",
			"PropertyEditor",
			"RemoteControl",
			"RemoteControlCommon",
			"RemoteControlProtocol",
			"Slate",
			"SlateCore",
			"StructUtilsEditor",
			"UnrealEd",
		});
	}
}
