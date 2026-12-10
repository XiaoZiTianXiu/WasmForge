// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// PROJ 9.1.1 for the web: the version the plugin's other platforms use, built as a static library with the pinned emsdk
// (static, no TIFF, no network, no tools; SQLite comes from the engine's SQLiteCore module, as on the other platforms).

using System.IO;
using UnrealBuildTool;

public class PROJ_Wasm : PROJ
{
	public PROJ_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		string Root = Path.Join(PluginDirectory, "Source", "ThirdParty", VcPkgInstalled, "wasm64-emscripten");
		PublicSystemIncludePaths.Add(Path.Join(Root, "include"));
		PublicAdditionalLibraries.Add(Path.Join(Root, "lib", "libproj.a"));

		// PROJ throws and catches C++ exceptions inside the library (it is compiled with -fexceptions, Emscripten exception
		// handling): the link keeps exception catching, which uses the emsdk's exception-enabled libc++ and libc++abi
		PublicSystemLibraries.Add("-sDISABLE_EXCEPTION_CATCHING=0");
	}
}
