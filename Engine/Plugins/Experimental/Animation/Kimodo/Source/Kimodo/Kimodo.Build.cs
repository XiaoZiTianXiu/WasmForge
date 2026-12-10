// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class Kimodo : ModuleRules
{
	public Kimodo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateIncludePaths.AddRange(
			new string[] {
				// Root of the ported Kimodo motion-correction C++ so its internal
				// includes ("Math/...", "AnimProcessing/...", "Compiler.h") resolve.
				Path.Combine(ModuleDirectory, "Private", "MotionCorrection"),
			}
			);


		// Everything the public headers include, so a future dependant can compile against them.
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"MovieScene",
				"MovieSceneTracks",
				"AnimGenOffline",
				"AnimGenOfflineRuntime",
				"EditorSubsystem",
				"ToolsetCore"
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetRegistry",
				"AsyncFunctionResult",
				"BlueprintGraph",
				"ControlRig",
				"ControlRigDeveloper",
				"Engine",
				"EditorViewport",
				"Json",
				"LevelSequence",
				"Projects",
				"Sequencer",
				"SequencerCore",
				"Settings",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"ToolWidgets",
				"UnrealEd",
				"Eigen"
			}
			);

		// The ported motion-correction code is third-party C++ (NVIDIA, Apache-2.0) built on Eigen,
		// so shadow warnings are relaxed and unity stays off to keep those translation units isolated.
		bUseUnity = false;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Off;

		// Known debt: this covers the whole module, so the Epic-authored Kimodo files go unanalyzed
		// too. Splitting the port into its own module is the intended follow-up.
		bDisableStaticAnalysis = true;

		// The motion-correction math uses UE types (FVector3f/FQuat4f/FTransform3f)
		// directly, so the module has no x86 SSE intrinsics and builds on ARM (Apple
		// Silicon, etc.).
	}
}
