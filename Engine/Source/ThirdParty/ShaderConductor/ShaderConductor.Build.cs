// Copyright Epic Games, Inc. All Rights Reserved.

using System;
using System.IO;
using UnrealBuildTool;

public class ShaderConductor : ModuleRules
{
	public ShaderConductor(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;
		
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(Target.UEThirdPartySourceDirectory, "ShaderConductor", "ShaderConductor", "Include"));

		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			string SCBinariesDir = Path.Combine(Target.UEThirdPartyBinariesDirectory, "ShaderConductor", "Mac");
			AddDependency(SCBinariesDir, "libdxcompiler.dylib");
			AddDependency(SCBinariesDir, "libShaderConductor.dylib");
			AddVersionDependency(SCBinariesDir, "libdxcompiler.dylib");
		}
        else if (Target.Platform == UnrealTargetPlatform.Win64)
        {
			string SCArchDir = Target.Architecture == UnrealArch.Arm64 ? "WinArm64" : "Win64";
			string SCBinariesDir = Path.Combine(Target.UEThirdPartyBinariesDirectory, "ShaderConductor", SCArchDir);
			AddDependency(SCBinariesDir, "dxcompiler.dll");
			AddDependency(SCBinariesDir, "ShaderConductor.dll", bAddPDB: true);
			AddVersionDependency(SCBinariesDir, "dxcompiler.dll");

			string SCLibPath = Path.Combine(Target.UEThirdPartySourceDirectory, "ShaderConductor", "ShaderConductor", "lib", SCArchDir, "ShaderConductor.lib");
			PublicAdditionalLibraries.Add(SCLibPath);
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			string SCBinariesDir = Path.Combine(Target.UEThirdPartyBinariesDirectory, "ShaderConductor", "Linux", "x86_64-unknown-linux-gnu");
			AddDependency(SCBinariesDir, "libdxcompiler.so");
			AddDependency(SCBinariesDir, "libShaderConductor.so");
			AddVersionDependency(SCBinariesDir, "libdxcompiler.so");
		}
		else
		{
			string Err = string.Format("Attempt to build against ShaderConductor on unsupported platform {0}", Target.Platform);
			System.Console.WriteLine(Err);
			throw new BuildException(Err);
		}
	}
	
	private void AddVersionDependency(string BinariesDir, string DxcompilerFilename)
	{
		// Read by ShaderCompilerCommon (DXCWrapper.cpp) as the version of the binaries. Absent for binaries built before it existed.
		string VersionPath = Path.Combine(BinariesDir, "ShaderConductorVersion.txt");
		if (File.Exists(VersionPath))
		{
			RuntimeDependencies.Add(VersionPath, StagedFileType.NonUFS);
		}
		else
		{
			// The version is written with new binaries, which must invalidate a makefile that was created without it.
			// A missing file is always treated as a change. The version itself cannot be an external dependency.
			ExternalDependencies.Add(Path.GetFullPath(Path.Combine(BinariesDir, DxcompilerFilename)));
		}
	}

	private void AddDependency(string BinariesDir, string Filename, bool bAddPDB = false)
	{
		string FullPath = Path.Combine(BinariesDir, Filename);
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicDelayLoadDLLs.Add(Filename);
			RuntimeDependencies.Add(FullPath, StagedFileType.NonUFS);
			if (bAddPDB)
			{
				RuntimeDependencies.Add(Path.ChangeExtension(FullPath, ".pdb"), StagedFileType.DebugNonUFS);
			}
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicDelayLoadDLLs.Add(FullPath);
			RuntimeDependencies.Add(FullPath);
			PublicAdditionalLibraries.Add(FullPath);
		}
		else if (Target.Platform == UnrealTargetPlatform.Linux)
        {
			PublicDelayLoadDLLs.Add(FullPath);
			RuntimeDependencies.Add(FullPath);
			PublicAdditionalLibraries.Add(FullPath);
		}
	}
}
