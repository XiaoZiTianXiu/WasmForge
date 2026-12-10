// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The WebGPU RHI test program, natively on Dawn (Win64) and in the browser (Wasm).

using UnrealBuildTool;

[SupportedPlatforms("Wasm", "Win64")]
public class WebGPUHelloTarget : TargetRules
{
	public WebGPUHelloTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Program;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		LinkType = TargetLinkType.Monolithic;
		LaunchModuleName = "WebGPUHello";

		bBuildDeveloperTools = false;
		bBuildWithEditorOnlyData = false;
		bCompileAgainstEngine = false;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstApplicationCore = true;
		bCompileICU = false;
		bIsBuildingConsoleApplication = true;
		// The Win64 build needs the WEBGPU_ES3_1 static shader platform name too
		bNeedsExtraShaderFormats = true;

		if (Target.Platform.ToString() == "Wasm")
		{
			// The data-driven platform info the RHI reads, embedded in the module's file system. ExtraLinkArgs is shell text: the
			// path goes inside double quotes with '\' (a file-name character on Linux and Mac) and '"' escaped for em++'s split
			string IniPath = System.IO.Path.Combine(UnrealBuildBase.Unreal.EngineDirectory.FullName, "Platforms", "Wasm", "Config", "DataDrivenPlatformInfo.ini").Replace(System.IO.Path.DirectorySeparatorChar, '/');
			WasmPlatform.ExtraLinkArgs = "--embed-file \"" + IniPath.Replace("\\", "\\\\", System.StringComparison.Ordinal).Replace("\"", "\\\"", System.StringComparison.Ordinal) + "@/Engine/Platforms/Wasm/Config/DataDrivenPlatformInfo.ini\"";
		}
	}
}
