// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Core for Wasm. UBT adds this folder's Public and Private to Core when it builds for
// Wasm (a <Module>_<Platform> rules subclass in the mirrored path).

using UnrealBuildTool;

public class Core_Wasm : Core
{
	public Core_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.Add("zlib");
		PublicDefinitions.Add("PLATFORM_SUPPORTS_LLM=0");
		// The memory Init line names the link's allocator (the Malloc target rule); private, so an allocator A/B rebuilds Core only
		PrivateDefinitions.Add("WASM_MALLOC_NAME=\"" + Target.WasmPlatform.Malloc + "\"");
		if (Target.WasmPlatform.bUseWasmExceptions)
		{
			bEnableExceptions = true;
		}
	}
}
