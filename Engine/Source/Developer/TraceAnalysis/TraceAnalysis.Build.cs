// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TraceAnalysis : ModuleRules
{
	public TraceAnalysis(ReadOnlyTargetRules Target) : base(Target)
	{
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Asio",
				"Cbor",
				"Core",
				"OpenSSL",
				"Sockets",
				"TraceLog",
			}
		);

        if (Target.bCompileAsioSSLSupport)
        {
	        PublicDefinitions.Add("WITH_SHARED_ASIO_SSL_SUPPORT=1");
        }
        else
        {
	        PublicDefinitions.Add("WITH_SHARED_ASIO_SSL_SUPPORT=0");
        }
	}
}
