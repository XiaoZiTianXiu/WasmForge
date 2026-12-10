// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class RemoteSession : ModuleRules
{
	public RemoteSession(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;
		
		PrivateIncludePaths.AddRange(
			new string[] {
			}
		);
			
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"MediaIOCore",
				"BackChannel",
				"ApplicationCore",
				"XRBase",
				// ... add other public dependencies that you statically link with here ...
			}
		);
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"InputDevice",
				"InputCore",
				"RHI",
				"Renderer",
				"RenderCore",
				"ImageWrapper",
				"MovieSceneCapture",
				"Sockets",
				"EngineSettings",
				"HeadMountedDisplay",
				"AugmentedReality",
				"AnalyticsET",
				// iOS uses the Apple Image Utils plugin for GPU accellerated JPEG compression
				"AppleImageUtils"
			}
		);

		// NetworkServiceDiscovery is optional - used for mDNS host advertisement.
		// We add the include path directly (not via PrivateIncludePathModuleNames)
		// to avoid UBT enforcing a plugin dependency, since this is a soft/runtime dependency.
		{
			string NSDPublicPath = Path.Combine(PluginDirectory, "..", "NetworkServiceDiscovery", "Source", "NetworkServiceDiscovery", "Public");
			if (Directory.Exists(NSDPublicPath))
			{
				PrivateIncludePaths.Add(NSDPublicPath);
				PrivateDefinitions.Add("WITH_NETWORK_SERVICE_DISCOVERY=1");
			}
			else
			{
				PrivateDefinitions.Add("WITH_NETWORK_SERVICE_DISCOVERY=0");
			}
		}

		if (Target.bBuildEditor == true)
		{
			//reference the module "MyModule"
			PrivateDependencyModuleNames.Add("EditorFramework");
			PrivateDependencyModuleNames.Add("UnrealEd");

			//PrivateDependencyModuleNames.Add("PixelStreaming");
			//PrivateDependencyModuleNames.Add("PixelStreamingServers");
			//PrivateDependencyModuleNames.Add("PixelStreamingEditor");


			if (Target.Platform == UnrealTargetPlatform.Win64 && Target.Architecture == UnrealArch.Arm64)
			{
				// libepicrtc.lib is missing for arm64
				PrivateDefinitions.Add("MISSING_LIBEPICRTC");
			}
			else
			{
				PrivateDependencyModuleNames.Add("PixelStreaming2");
				PrivateDependencyModuleNames.Add("PixelStreaming2Settings");
				PrivateDependencyModuleNames.Add("PixelStreaming2Servers");
				PrivateDependencyModuleNames.Add("PixelStreaming2Editor");
			}
		}
	}
}
