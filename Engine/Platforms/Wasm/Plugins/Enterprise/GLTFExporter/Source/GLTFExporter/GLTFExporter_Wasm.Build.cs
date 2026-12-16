// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class GLTFExporter_Wasm : GLTFExporter
{
	public GLTFExporter_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDefinitions.Remove("GLTF_EXPORT_ENABLE=0");
		PublicDefinitions.Add("GLTF_EXPORT_ENABLE=1");

		PrivateIncludePathModuleNames.Add("InterchangeImport");
	}
}
