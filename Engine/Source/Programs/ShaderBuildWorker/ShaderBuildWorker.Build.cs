// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class ShaderBuildWorker : ModuleRules
{
	public ShaderBuildWorker(ReadOnlyTargetRules Target) : base(Target)
	{
		bTreatAsEngineModule = true;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"Core",
				"DerivedDataBuildWorker",
				"DerivedDataCache",
				"Projects",
				"RenderCore",
				"RHI",
				"SandboxFile",
				"ShaderCompilerCommon",
				"Sockets",
				"TargetPlatform",
				"TraceLog",
			});

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			RuntimeDependencies.Add(Path.Combine(Target.WindowsPlatform.DirectXDllDir, "d3dcompiler_47.dll"));
		}
	}
}
