// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class WebSocketNetworking  : ModuleRules
	{
		public WebSocketNetworking(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
                {
					"Engine"
                }
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"NetCore",
					"EngineSettings",
					"ImageCore",
					"Sockets",
					"PacketHandler",
					"OpenSSL",
					"libWebSockets",
					"zlib"
				}
			);

			PublicDefinitions.Add("USE_LIBWEBSOCKET=1");
		}
	}
}
