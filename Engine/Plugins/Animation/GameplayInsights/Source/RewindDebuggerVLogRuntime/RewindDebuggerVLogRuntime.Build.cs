// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class RewindDebuggerVLogRuntime : ModuleRules
	{
		public RewindDebuggerVLogRuntime(ReadOnlyTargetRules Target) : base(Target)
		{
			bAllowUETypesInNamespaces = true;

			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DebugDraw",
				"Engine",
				"RewindDebuggerRuntimeInterface",
				// SlateIM (+ its Slate/SlateCore transitives) drives FVisualDebugControlPanel, the runtime SlateIM debug surface that exposes the VLog and UE::DebugDraw CVar/filter knobs.
				// Module is Type=Runtime so the panel builds and runs in standalone game builds as well as the editor.
				"Slate",
				"SlateCore",
				"SlateIM",
				"TraceBasedDebuggers",
				"TraceLog"
			});

			// "Settings" hosts ISettingsModule, meaningful only in editor builds.
			// The Settings module precompiles for any target, but the only use site in VisualDebugControlPanel is #if WITH_EDITOR gated, so we mirror that here.
			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("Settings");
			}
		}
	}
}

