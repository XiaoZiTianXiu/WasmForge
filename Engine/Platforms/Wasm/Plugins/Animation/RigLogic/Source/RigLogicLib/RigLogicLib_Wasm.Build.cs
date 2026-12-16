// Copyright Epic Games, Inc. All Rights Reserved.

namespace UnrealBuildTool.Rules
{
	public class RigLogicLib_Wasm : RigLogicLib
	{
		public RigLogicLib_Wasm(ReadOnlyTargetRules Target) : base(Target)
		{
			// Disable x86/ARM runtime CPU feature probing (CPUID / getauxval) on WebAssembly targets.
			PrivateDefinitions.Remove("RL_AUTODETECT_SSE");
			PrivateDefinitions.Remove("RL_AUTODETECT_HALF_FLOATS");
			PrivateDefinitions.Add("RL_BUILD_WITH_HALF_FLOATS");
		}
	}
}
