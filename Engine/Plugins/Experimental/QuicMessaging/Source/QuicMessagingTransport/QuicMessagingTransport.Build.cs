// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class QuicMessagingTransport : ModuleRules
	{
		public QuicMessagingTransport(ReadOnlyTargetRules Target) : base(Target)
		{
			bEnableExceptions = true;
			//bUseRTTI = true;

			if (Target.Platform == UnrealTargetPlatform.Win64) {

				PublicSystemLibraries.AddRange(
					new string[] {
						"shlwapi.lib",
						"crypt32.lib"
					}
				);

			}
			
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"MsQuic",
					"MsQuicRuntime"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Messaging",
					"Networking",
					"SSL"
				}
			);

			PrivateIncludePaths.AddRange(
				new string[] {
					"QuicMessagingTransport/Private",
					"QuicMessagingTransport/Public",
				}
			);

			AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
		}
	}
}
