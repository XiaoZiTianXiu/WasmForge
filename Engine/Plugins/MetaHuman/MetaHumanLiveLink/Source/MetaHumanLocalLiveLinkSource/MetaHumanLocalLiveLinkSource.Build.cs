// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using UnrealBuildTool.Rules;

public class MetaHumanLocalLiveLinkSource : ModuleRules
{
	public MetaHumanLocalLiveLinkSource(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] {
			"MetaHumanLiveLinkSource",
		});
			
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"LiveLink",
			"LiveLinkInterface",
			"MediaUtils",
			"MediaAssets",
			"MediaFrameworkUtilities",
			"MediaProfile",
			"SlateCore",
			"Slate",
			"InputCore",
			"UMG",
			"Engine",
			"AudioPlatformConfiguration",
			"MetaHumanPipelineCore",
			"MetaHumanImageViewer",
			"MetaHumanCoreTech",
			"SpeechAnimationSolver",
		});

		if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
		{
			PrivateDependencyModuleNames.AddRange(new string[] {
				"AudioMixerWasapi",
			});
		}

		if (Target.Type == TargetType.Editor)
		{
			PrivateDependencyModuleNames.Add("EditorWidgets");
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("PropertyEditor");
		}
	}
}
