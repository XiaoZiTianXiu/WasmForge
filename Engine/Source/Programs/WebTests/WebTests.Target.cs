// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class WebTestsTarget : TestTargetRules
{
	public WebTestsTarget(TargetInfo Target) : base(Target)
	{
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstApplicationCore = true;

		// Enable embedded CA certificate bundle for WebTests
		// WebTests runs in LLT sandbox where file-based loading may fail
		// Games can keep this disabled (default 0) to load from disk and reduce executable size
		GlobalDefinitions.Add("UE_SSL_EMBED_CACERT_PEM_ENABLED=1");
	}
}
