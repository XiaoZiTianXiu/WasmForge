// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The IoStore HTTP client (IoStore on demand) on Wasm runs over the browser's fetch() (Private/CoreHttp/FetchClient.inl).

using UnrealBuildTool;

public class IoStoreHttpClient_Wasm : IoStoreHttpClient
{
	public IoStoreHttpClient_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		// No OpenSSL in the browser build (and no TLS sockets to use it on)
		PrivateDependencyModuleNames.Remove("OpenSSL");
		PrivateDefinitions.Remove("IAS_HTTP_HAS_OPENSSL=1");
		PrivateDefinitions.Add("IAS_HTTP_HAS_OPENSSL=0");

		// The client runs over the browser's fetch() (Private/CoreHttp/FetchClient.inl): the browser owns connections, TLS and
		// HTTP/2, so neither the socket client nor nghttp2 is compiled
		PrivateDefinitions.Add("IAS_HTTP_FETCH=1");
		PrivateDependencyModuleNames.Remove("nghttp2");
	}
}
