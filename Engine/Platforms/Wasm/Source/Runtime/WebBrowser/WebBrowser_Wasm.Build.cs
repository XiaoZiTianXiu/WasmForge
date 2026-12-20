// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class WebBrowser_Wasm : WebBrowser
{
	public WebBrowser_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePaths.Add(Path.Combine(EngineDirectory, "Platforms/Wasm/Source/Runtime/WebBrowser/Public"));
		PrivateIncludePaths.Add(Path.Combine(EngineDirectory, "Platforms/Wasm/Source/Runtime/WebBrowser/Private/Wasm"));
	}

	protected override bool bPlatformSpecificWebBrowser => true;
}
