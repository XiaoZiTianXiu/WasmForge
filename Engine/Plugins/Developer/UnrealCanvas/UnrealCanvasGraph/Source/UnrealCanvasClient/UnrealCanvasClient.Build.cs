// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealCanvasClient : ModuleRules
{
	public UnrealCanvasClient(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Deliberately free of Slate, UnrealEd and EdGraph. This module is the canvas document model
		// and the server client, so it has to stay usable headless (automation tests,
		// commandlets) and from other consumers -- UnrealCanvasBridge already talks to the server and
		// should end up here rather than keeping its own copy.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			// Public rather than private because a request handle is part of this module's public
			// surface: FUnrealCanvasServerClient::PostStream hands one back so a caller can cancel a
			// response it deliberately never reads (see the comment on that function).
			"HTTP",
			"Json",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// Decoding result images to pixels. ImageWrapper/ImageCore rather than Engine's FImageUtils
			// on purpose: they are Runtime modules with no RHI, so image decode stays testable under
			// -nullrhi and the Slate half of the job stays in UnrealCanvasViewers.
			"ImageCore",
			"ImageWrapper",
			"JsonUtilities",
			"Projects",
		});
	}
}
