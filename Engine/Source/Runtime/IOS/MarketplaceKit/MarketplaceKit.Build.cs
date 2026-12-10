// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;
using System;

public class MarketplaceKit : ModuleRules
{
	public MarketplaceKit(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"Engine",
		});

		// Embed the pre-built MarketplaceKitWrapper framework into the app bundle
		PublicAdditionalFrameworks.Add(new Framework(
			"MarketplaceKitWrapper",
			Path.Combine(ModuleDirectory, "MarketplaceKitWrapper.embeddedframework.zip"),
			Framework.FrameworkMode.Copy));

		// Weak-link so the app launches even if the framework is unavailable at runtime
		PublicWeakFrameworks.Add("MarketplaceKitWrapper");
	}
}
