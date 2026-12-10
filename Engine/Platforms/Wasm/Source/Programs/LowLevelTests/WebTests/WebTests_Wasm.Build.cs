// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// [HTTP] runs over the browser's fetch(), and [WebSockets] (where the WebSockets module has a Wasm backend) over the browser's WebSocket
public class WebTests_Wasm : WebTests
{
	static WebTests_Wasm()
	{
		// TestMetadata only exists in test mode (see WebTests)
		if (InTestMode)
		{
			TestMetadata.SupportedPlatforms.Add(UnrealTargetPlatform.Wasm);
			// Build-only until there is a Wasm low-level test build factory to deploy and run it
			TestMetadata.PlatformsRunUnsupported.Add(UnrealTargetPlatform.Wasm);
			// The host bounds fetch()'s connect: Node gives up after 10 s, and Chrome shares one pending connect between requests
			// to a host, so a 15 s connect timeout cannot be measured. Only generated BuildGraph test metadata reads this; a local
			// run passes the exclusion itself (see WebTests/README.md).
			TestMetadata.PlatformTags[UnrealTargetPlatform.Wasm] = "~[ConnectTimeout]";
		}
	}

	public WebTests_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
