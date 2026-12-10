// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// TraceLog's platform layer for the web (Private/Trace/Detail/Wasm/WasmTrace.cpp): trace connections over a WebSocket relay.

using UnrealBuildTool;

public class TraceLog_Wasm : TraceLog
{
	public TraceLog_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
