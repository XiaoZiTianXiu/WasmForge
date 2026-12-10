// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// HTTP for Wasm is the browser's fetch() (Private/WasmHttp.cpp), on the generic event loop HTTP thread: no libcurl, no local
// server, no Unix sockets.

using UnrealBuildTool;

public class HTTP_Wasm : HTTP
{
	protected override bool bPlatformSupportsLocalHttpServer { get { return false; } }
	protected override bool bPlatformSupportsUnixSockets { get { return false; } }
	// fetch() refuses CONNECT and TRACE (forbidden methods). The two defines differ at run time: without UE_HTTP_SUPPORT_VERB_CONNECT
	// the common PreCheck stops a CONNECT request with a fatal checkf (as on other platforms that turn it off), while
	// UE_HTTP_SUPPORT_VERB_TRACE has no run-time consumer (only WebTests reads it to pick its methods), so a TRACE request is made
	// and fails as Other when the browser refuses it
	protected override bool bPlatformSupportsVerbConnect { get { return false; } }
	protected override bool bPlatformSupportsVerbTrace { get { return false; } }
	// The fetch() slot table (Private/WasmHttp.cpp) is sized from http.MaxConcurrentRequests when the HTTP thread is made. The HTTP
	// module starts before ini or device profile cvars are applied, so the start value is the cvar's default
	// (DefaultMaxConcurrentRequests); at run time the cvar can lower the limit but not raise it, as on platforms that size their
	// HTTP memory pool at boot
	protected override bool bPlatformSupportToIncreaseMaxRequestsAtRuntime => false;

	public HTTP_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
