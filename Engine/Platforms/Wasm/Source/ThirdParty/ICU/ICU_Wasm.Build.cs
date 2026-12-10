// Copyright Epic Games, Inc. All Rights Reserved.
// ICU on Wasm, for targets that ask for it (WasmTargetRules.bICU, -WasmICU): the engine's ICU 78.1 with the minimal source
// list and defines of its BuildForUE/CMakeLists.txt (one static library, no file I/O: the data is read through the engine's
// file system), prebuilt by Engine/Platforms/Wasm/Build/BuildThirdParty.py ICU.

using System.IO;
using UnrealBuildTool;

public class ICU_Wasm : ICU
{
	protected override string ICUVersion => ICU78VersionString;

	public ICU_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		// Linked only by a build with ICU: without it a module that depends on ICU (for its headers) links nothing
		if (!Target.bCompileICU)
		{
			return;
		}
		// wasm64 objects serve both 64-bit memory modes (MEMORY64=2 lowers the pointers at link time); there is no wasm32 build
		string Library = Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "ICU", "wasm64", "libicu.a");
		if (!File.Exists(Library))
		{
			throw new BuildException("ICU for Wasm: {0} is missing. Restore it from source control, or rebuild it with Engine/Platforms/Wasm/Build/BuildThirdParty.py ICU", Library);
		}
		PublicAdditionalLibraries.Add(Library);
	}
}
