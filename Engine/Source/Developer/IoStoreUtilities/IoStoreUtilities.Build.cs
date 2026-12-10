// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatformGroups("Desktop")]
public class IoStoreUtilities : ModuleRules
{
	public IoStoreUtilities (ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePathModuleNames.AddRange(new string[] {
			"StorageServerClient",
			"TargetPlatform",
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"AssetRegistry",
			"CookMetadata",
			"Core",
			"CoreUObject",
			"DerivedDataCache",
			"DeveloperToolSettings",
			"DevHttp",
			"Json",
			"PakFile",
			"Projects",
			"RenderCore",
			"RSA",
			"SandboxFile",
			"Sockets",
			"StudioTelemetry",
			"ShaderRuntime",
			"RHI",
			"Zen",
		});

		PublicIncludePathModuleNames.AddRange(new string[] {
			"Zen",
			"CoreUObject",
		});
	}
}
