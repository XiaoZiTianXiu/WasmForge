// Copyright Epic Games Tools LLC
//   Licenced under the Unreal Engine EULA

using System.IO;
using UnrealBuildTool;

public class BinkMediaPlayerSDK_Wasm : BinkMediaPlayerSDK
{
	protected override string LibRootDirectory { get { return GetModuleDirectoryForSubClass(GetType()).FullName; } }
	protected override string LibName { get { return "libBinkUnrealWasm64.a"; } }

	public BinkMediaPlayerSDK_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		// The browser services the library imports (timer, files, Web Audio): bink_wasm_* in binkwasm_library.js
		PublicSystemLibraries.Add("--js-library=" + Path.Combine(LibDirectory, "binkwasm_library.js"));
	}
}
