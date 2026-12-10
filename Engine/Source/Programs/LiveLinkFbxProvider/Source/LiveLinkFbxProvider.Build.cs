// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LiveLinkFbxProvider : ModuleRules
{
	public LiveLinkFbxProvider(ReadOnlyTargetRules Target) : base(Target)
	{
		IWYUSupport = IWYUSupport.None;
		bUseRTTI = false;

		// Unreal dependency modules
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"Core",
			"CoreUObject",
			"Projects",
			"LiveLinkInterface",
			"LiveLinkMessageBusFramework",
			"Messaging",
			"UdpMessaging",
		});

		PrivateIncludePathModuleNames.AddRange(new string[] {
			"Launch",
		});

		AddEngineThirdPartyPrivateStaticDependencies(Target, "FBX");
	}
}
