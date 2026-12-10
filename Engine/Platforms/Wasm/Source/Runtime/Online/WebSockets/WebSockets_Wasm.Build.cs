// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// The browser's WebSocket, owned by the browser main thread (Private/WasmWebSocketChannel.h). The browser owns the
// connection and TLS, so there is no libwebsockets, WinHttp or OpenSSL dependency.
public class WebSockets_Wasm : WebSockets
{
	protected override bool PlatformSupportsLibWebsockets => false;

	protected override bool bPlatformSupportsWinHttpWebSockets => false;

	protected override bool bPlatformSupportEventLoop => false;

	protected override bool ShouldUseModule => true;

	protected override string WebSocketsManagerPlatformInclude => "WasmWebSocketsManager.h";

	protected override string WebSocketsManagerPlatformClass => "FWasmWebSocketsManager";

	public WebSockets_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
