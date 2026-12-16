// Copyright Epic Games, Inc. All Rights Reserved.

namespace UnrealBuildTool.Rules
{
	public class ACLPlugin_Wasm : ACLPlugin
	{
		public ACLPlugin_Wasm(ReadOnlyTargetRules Target) : base(Target)
		{
			// WebAssembly targets compile with Emscripten SIMD128 SSE2 emulation enabled by WasmToolChain.
			if (!Target.WasmPlatform.bSimd128 || !Target.WasmPlatform.bSseEmulation)
			{
				PublicDefinitions.Add("RTM_NO_INTRINSICS=1");
			}
		}
	}
}
