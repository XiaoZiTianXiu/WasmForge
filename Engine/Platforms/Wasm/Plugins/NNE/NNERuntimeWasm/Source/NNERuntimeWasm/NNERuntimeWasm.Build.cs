// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class NNERuntimeWasm : ModuleRules
{
	public NNERuntimeWasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NNE",
			"RenderCore",
			"RHI"
		});

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"Json",
				"WebGPURHI"
			});

			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_nne.js"));

			// Stage vendored ONNX Runtime Web distribution when present (lazy-loaded on first model creation).
			string OrtWebDir = Path.Combine(PluginDirectory, "ThirdParty", "OnnxRuntimeWeb");
			if (Directory.Exists(OrtWebDir))
			{
				foreach (string FilePath in Directory.GetFiles(OrtWebDir))
				{
					string FileName = Path.GetFileName(FilePath);
					RuntimeDependencies.Add("$(TargetOutputDir)/wasm-nne/" + FileName, FilePath, StagedFileType.NonUFS);
				}
			}
		}
	}
}
