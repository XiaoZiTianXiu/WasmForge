// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The file systems the Wasm build runs on, mounted at the top of main().

#pragma once

#include "CoreTypes.h"
#include "Containers/ContainersFwd.h"

struct FWasmStartup
{
	/**
	 * Mounts WasmFS backends (must run off the browser main thread, which PROXY_TO_PTHREAD gives main()):
	 * - /<Project>/Saved: OPFS behind the case-insensitive backend (browser only; memory in Node),
	 * - one fetch-backed read-only file per entry of the page's manifest (Module.wasmManifest: [{path, url}]),
	 *   read with HTTP range requests in chunks cached in JavaScript memory,
	 * - everything else: the memory backend (WasmFS's default root).
	 * Returns false (and prints why) when a mount fails.
	 */
	static CORE_API bool MountFileSystems(const ANSICHAR* ProjectName);

	/**
	 * Ends the process from main() without running static destructors: they would run on the browser main thread (exit
	 * happens there), where UE's thread checks fail. Prints the harness marker `HARNESS EXIT <code>` first.
	 */
	[[noreturn]] static CORE_API void ExitProcess(int32 ExitCode);

	/** True when running under Node (the Core smoke tests), false in a browser */
	static CORE_API bool IsNode();

	/** True when MountFileSystems put /<Project>/Saved on OPFS, which the page's other instances (a reload, a second tab) share */
	static CORE_API bool IsSavedOnOpfs();

	/**
	 * True when a pthread's log lines must be printed on the browser main thread to reach the page's console
	 * (FWasmPlatformMisc::LocalPrint): WebKit (Safari, every iOS browser, WKWebView) keeps a Worker's console output out of the
	 * page's console (Web Inspector lists each Worker's console apart; a WKWebView's console hook runs in the page only), while
	 * Chromium and Firefox show it there. Decided once by MountFileSystems, before the engine logs; false in Node
	 */
	static CORE_API bool IsWorkerLogOnMainThread();

	/**
	 * The absolute URL of a fetch-backed file of the manifest, by its path (case-insensitive); false for any other file.
	 * The IoStore reader fetches container ranges itself (GenericPlatformIoDispatcher.cpp)
	 */
	static CORE_API bool GetFetchUrl(const TCHAR* Path, FString& OutUrl);
};
