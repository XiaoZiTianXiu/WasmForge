// Copyright Epic Games, Inc. All Rights Reserved.
// MikkTSpace compiled for Wasm (wasm64 + pthreads + SIMD128) via:
//   python Engine/Platforms/Wasm/Build/BuildThirdParty.py MikkTSpace

using System.IO;
using UnrealBuildTool;

public class MikkTSpace_Wasm : MikkTSpace
{
	public MikkTSpace_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDefinitions.Remove("WITH_MIKKTSPACE=0");
		string MikkLib = Path.Combine(EngineDirectory, "Platforms", "Wasm", "Intermediate", "ThirdParty", "MikkTSpace", "wasm64", "libMikkTSpace.a");
		if (File.Exists(MikkLib))
		{
			PublicAdditionalLibraries.Add(MikkLib);
			PublicDefinitions.Add("WITH_MIKKTSPACE=1");
		}
		else
		{
			// Allow targets that do not require runtime tangent generation to link without prebuilding MikkTSpace,
			// while unlocking GeometryProcessing/GeometryScripting/Cesium once BuildThirdParty.py MikkTSpace is run.
			PublicDefinitions.Add("WITH_MIKKTSPACE=0");
		}
	}
}
