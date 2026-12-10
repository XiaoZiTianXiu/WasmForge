// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// PakFile for Wasm: the platform's own file IoStore (WasmPlatformIoDispatcher.cpp, CreatePlatformFileIoStore).

using UnrealBuildTool;

public class PakFile_Wasm : PakFile
{
	public PakFile_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		// Public, as the other platforms' PakFile rules set it: it also guards CreatePlatformFileIoStore's PAKFILE_API declaration in
		// IoDispatcherFileBackendTypes.h (Internal), which the modules that include that header then see as the module itself does
		PublicDefinitions.Add("PLATFORM_IMPLEMENTS_IO=1");
		// Its reads run synchronously, so a run without threads uses it too. Only IoDispatcherFileBackend.cpp (this module's) reads it
		PrivateDefinitions.Add("PLATFORM_FILE_IOSTORE_WITHOUT_THREADS=1");
	}
}
