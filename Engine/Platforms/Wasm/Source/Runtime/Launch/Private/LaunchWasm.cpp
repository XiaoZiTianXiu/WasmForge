// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Main() for Wasm. With -sPROXY_TO_PTHREAD, main() runs on a pthread, so the engine
// loop (GuardedMain) runs to its end there as on Linux (Launch/Private/Unix/LaunchUnix.cpp through CommonUnixMain); the browser
// main thread stays free for WebGPU, input and audio.

#include "CoreMinimal.h"
#include "LaunchEngineLoop.h"
#include "Misc/CommandLine.h"
#include "WasmStartup.h"
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern int32 GuardedMain(const TCHAR* CmdLine);

int main(int ArgC, char* ArgV[])
{
	// Static initialization ran on the browser main thread, which keeps the
	// EStaticInit task tag and is the static thread, so IsInGameThread() there said yes (IsRunningDuringStaticInit) while its
	// thread id said no. The game thread is this pthread: the browser main thread (the WebGPU executor) is no game thread.
	emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(),
		[](void*) { FTaskTagScope::SetTagNone(); }, nullptr);

	// The project this binary was built for; the engine's UnrealGame (a Blueprint-only project) takes it from -project=
	FWasmStartup::MountFileSystems(FWasmPlatformProcess::ResolveProjectName(ArgC, ArgV));

	// The command line from argv (the page passes ?args= as arguments), quoting arguments with spaces
	FString CommandLine;
	for (int32 Index = 1; Index < ArgC; ++Index)
	{
		FString Argument = UTF8_TO_TCHAR(ArgV[Index]);
		if (Argument.Contains(TEXT(" ")) && !Argument.Contains(TEXT("\"")))
		{
			int32 Equals = INDEX_NONE;
			Argument = Argument.FindChar(TEXT('='), Equals)
				? Argument.Left(Equals + 1) + TEXT("\"") + Argument.Mid(Equals + 1) + TEXT("\"")
				: TEXT("\"") + Argument + TEXT("\"");
		}
		CommandLine += (CommandLine.IsEmpty() ? TEXT("") : TEXT(" ")) + Argument;
	}

	const int32 ErrorLevel = GuardedMain(*CommandLine);
	FEngineLoop::AppExit();
	FWasmStartup::ExitProcess(ErrorLevel);
}
