// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DTLSHandlerComponent : ModuleRules
{
    public DTLSHandlerComponent(ReadOnlyTargetRules Target) : base(Target)
	{
        PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
                "CoreUObject",
				"NetCore",
                "PacketHandler",
                "Engine",
			}
		);

		if (bPlatformSupportsOpenSSL)
		{
			PublicDefinitions.Add("UE_WITH_DTLS=1");

			PublicDependencyModuleNames.Add("SSL");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
		}
		else
		{
			PublicDefinitions.Add("UE_WITH_DTLS=0");
			PrivateDefinitions.Add("WITH_SSL=0");
		}
	}

	protected virtual bool bPlatformSupportsOpenSSL
	{
		get
		{
			return
				Target.Platform == UnrealTargetPlatform.Mac ||
				Target.Platform == UnrealTargetPlatform.Win64 ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.Unix) ||
				Target.Platform == UnrealTargetPlatform.IOS ||
				Target.Platform == UnrealTargetPlatform.Android;
		}
	}
}