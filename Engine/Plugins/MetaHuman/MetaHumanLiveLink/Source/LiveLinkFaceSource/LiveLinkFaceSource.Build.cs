// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LiveLinkFaceSource : ModuleRules
{
	public LiveLinkFaceSource(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Engine"
			}
			);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"LiveLink",
				"LiveLinkInterface",
				"Slate",
				"SlateCore",
				"InputCore",
				"HTTP",
				"Json", 
				"JsonUtilities",
				"Networking",
				"Sockets",
				"MetaHumanCoreTech",
				"MetaHumanLiveLinkSource",
				"CaptureProtocolStack",
				"CaptureUtils"
			}
			);
	}
}
