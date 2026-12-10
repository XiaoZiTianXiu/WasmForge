// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class UAFCQTestSuite : ModuleRules
{
	public UAFCQTestSuite(ReadOnlyTargetRules Target) : base(Target)
	{
		// Immediate-notify test node types live in the UE::UAF namespace, matching the runtime types.
		bAllowUETypesInNamespaces = true;

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		bTreatAsEngineModule = true;

		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
		);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
		);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"UnrealEd"
				// ... add other public dependencies that you statically link with here ...
			}
		);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AutoRTFM",
				"CoreUObject",
				"SourceControl",
				"AssetRegistry",
				"CQTest",
				"GameplayTags",
				"Engine",
				"PropertyEditor",
				"UAF",
				"WorkspaceEditor",
				"UAFEditor",
				"StateTreeModule",
				"StateTreeEditorModule",
				"UAFStateTree",
				"UAFLayering",
				"UAFLayeringUncookedOnly",
				"UAFLayeringEditor",
				"UAFTestSuite",
				"UAFStateTreeEditor",
				"UAFAnimGraph",
				"UAFAnimGraphEditor",
				"UAFAnimNode",
				"UAFAnimNodeEditor",
				"UAFUncookedOnly",
				"RigVM",
				"RigVMDeveloper",
				"UAFAnimNode",
				"UAFAnimNodeTestData",
				"UAFDefaultNotifies",
				"PropertyBindingUtils",
				"UAFChooser",
				"UAFChooserEditor",
				"BlueprintGraph",
				"Chooser",
				"ChooserEditor",
				"ProxyTable",
				"AnimGen",
				"AnimDatabase",
				"ACLPlugin",
				"AnimationCore",
				"ControlRig",
				"PoseSearch",
				"UAFPoseSearch",
				"UAFMirroring",
				"AnimationModifiers",
				"AnimationBlueprintLibrary",
				"RigVMEditor",
				"ControlRigEditor",
				"ControlRigDeveloper",
				"UAFAnimNodeEditor",
				"MassCore",
				"MassEntity",
				"MassSimulation",
				"MassCharacterTrajectory",
				"UAFControlRig",
				"UAFMass",
				"Slate",
				"SlateCore",
				"InputCore",
				"Projects",
				"AssetDefinition",
				"HierarchyTableRuntime",
				"HierarchyTableAnimationRuntime",
				"SceneOutliner",
				"GraphEditor",
				"Mover"

				// ... add private dependencies that you statically link with here ...
			}
		);

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
		);

		// The Mover coverage tests use UMoverComponent::FindTickFunction where the stream has it, and the standalone backend's
		// FindTickFunction otherwise.
		string MoverComponentHeader = Path.Combine(EngineDirectory, "Plugins", "Experimental", "Mover", "Source", "Mover", "Public", "MoverComponent.h");
		bool bHasMoverTickFunctionRef = File.Exists(MoverComponentHeader) && File.ReadAllText(MoverComponentHeader).Contains("FMoverTickFunctionRef FindTickFunction(");
		PrivateDefinitions.Add("UAF_COVERAGE_MOVER_TICK_FUNCTION_REF=" + (bHasMoverTickFunctionRef ? "1" : "0"));
	}
}
