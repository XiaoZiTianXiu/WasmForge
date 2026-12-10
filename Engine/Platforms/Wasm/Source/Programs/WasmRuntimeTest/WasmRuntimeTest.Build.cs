// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// See WasmRuntimeTest.Target.cs.

using UnrealBuildTool;

public class WasmRuntimeTest : ModuleRules
{
	public WasmRuntimeTest(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Projects", "ApplicationCore", "InputCore", "SlateCore", "Slate", "Sockets", "HTTP", "Icmp",
			"OodleDataCompression", "ImageWrapper", "FreeType2", "zlib", "UElibPNG" });
	}
}
