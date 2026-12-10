// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WebSocketServer : ModuleRules
{
	protected virtual bool bPlatformSupportsWebSocketServer
	{
		get
		{
			return
				Target.Platform == UnrealTargetPlatform.Win64 ||
				Target.Platform == UnrealTargetPlatform.Mac ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.Unix);
		}
	}

	public WebSocketServer(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
		});

		if (bPlatformSupportsWebSocketServer)
		{
			AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL", "libWebSockets", "zlib");
			PrivateDependencyModuleNames.Add("SSL");
		}

		PublicDefinitions.Add("WEBSOCKETSERVER_PACKAGE=1");
		PublicDefinitions.Add("WITH_WEBSOCKETSERVER=" + (bPlatformSupportsWebSocketServer ? "1" : "0"));
	}
}
