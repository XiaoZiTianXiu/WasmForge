// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DebugDraw : ModuleRules
	{
		public DebugDraw(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(new string[]
			{
				"Core"
			});

			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"AutoRTFM",
				"CoreUObject",
				"Engine",
				"Projects",
				"RenderCore",
				"Renderer",
				"RHI",
				// SlateCore + Slate are used only by the one-shot glyph table bake at module init
				// (BakeGlyphTable_GT, gated on UE_DEBUG_RENDERING_ENABLED).
				// The runtime Text() hot path never calls into Slate; pages are pinned via FTextureRHIRef so Slate eviction cannot reclaim them.
				"SlateCore",
				"Slate",
			});
		}
	}
}
