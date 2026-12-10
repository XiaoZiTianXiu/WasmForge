// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class WinVirtualKeyboard : ModuleRules
	{
		// adds the WinVirtualKeyboard.DrawOcclusionRect console command to visualize the occlusion rect in non-shipping builds
		static readonly bool bWithDebugRendering = true;

		public WinVirtualKeyboard(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.Add("SlateCore");
			PrivateDependencyModuleNames.Add("Slate");
			PrivateDependencyModuleNames.Add("ApplicationCore");
			PublicDependencyModuleNames.Add("Core");
			PublicSystemLibraries.Add("WindowsApp.lib");

			if (bWithDebugRendering && Target.Configuration != UnrealTargetConfiguration.Shipping)
			{
				PrivateDefinitions.Add("WITH_DEBUG_DRAW=1");
				PublicDependencyModuleNames.Add("Engine");
			}
			else
			{
				PrivateDefinitions.Add("WITH_DEBUG_DRAW=0");
			}
		}
	}
}
