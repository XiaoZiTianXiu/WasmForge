// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// main() of a low-level test program on the web platform (Node or a page). As LaunchWasm.cpp: main runs on its own pthread
// (-sPROXY_TO_PTHREAD), so a test may block (sleep, wait) while the browser main thread runs fetch() and the other proxied work.

#if PLATFORM_WASM
#include "TestRunner.h"

#include "CoreGlobals.h"
#include "Misc/OutputDeviceDebug.h"
#include "Misc/OutputDeviceRedirector.h"
#include "WasmStartup.h"

#include <emscripten/proxying.h>
#include <emscripten/threading.h>

const char* GetProcessExecutablePath()
{
	// No additional-arguments file next to the program: the command line is argv (Node) or the page's arguments
	return nullptr;
}

const char* GetCacheDirectory()
{
	return "/tmp";
}

static void InitializeWasmPlatform()
{
	GLog->AddOutputDevice(new FOutputDeviceDebug());
}

int main(int argc, const char* argv[])
{
	// Static initialization ran on the browser main thread, which keeps the EStaticInit task tag (LaunchWasm.cpp)
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void*) { FTaskTagScope::SetTagNone(); }, nullptr);
	// A test program has no project: its files (Saved, temporary files of the tests) live under /LowLevelTests
	FWasmStartup::MountFileSystems("LowLevelTests");

	FTestDelegates::GetGlobalPlatformSetup().BindStatic(&InitializeWasmPlatform);
	const int Result = RunTests(argc, argv);
	// Ends the process without static destructors on the browser main thread; prints HARNESS EXIT <code> first
	FWasmStartup::ExitProcess(Result);
}
#endif // PLATFORM_WASM
