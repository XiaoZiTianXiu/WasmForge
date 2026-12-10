// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using UnrealBuildTool;

public class SocketSubsystemSteamIP : ModuleRules
{
	public SocketSubsystemSteamIP(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDefinitions.Add("SOCKETSUBSYSTEMSTEAMIP_MODULE=1");
		Type = ModuleType.CPlusPlus;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Engine",
				"NetCore",
				"Sockets",
				"OnlineSubsystemUtils"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreOnline",
				"SteamShared",
				"CoreUObject"
			}
		);
		AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");
	}
}
