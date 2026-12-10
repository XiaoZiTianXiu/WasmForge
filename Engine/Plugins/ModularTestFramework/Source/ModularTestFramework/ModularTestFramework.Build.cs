// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModularTestFramework : ModuleRules
{
	public ModularTestFramework(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"DeveloperSettings",
			"Engine",
			"ModularTestResolver",
		});

		// IrisCore: FNetRefHandle + UObjectReplicationBridge for handle resolution.
		PrivateDependencyModuleNames.Add("IrisCore");

		// Messaging: FMTFOpTransport rides the bus; forward-declared in public handler header.
		PrivateDependencyModuleNames.Add("Messaging");
		PrivateDependencyModuleNames.Add("MessagingCommon");

		// AutomationMessages: the FindWorkers worker census reuses FAutomation's discovery messages.
		PrivateDependencyModuleNames.Add("AutomationMessages");

		// NetCore: FNetIDVariant operator<< for handle wire identity.
		PrivateDependencyModuleNames.Add("NetCore");

		// IPluginManager: worker bootstrap mounts test-companion plugins.
		PrivateDependencyModuleNames.Add("Projects");

		// GameFeatures: observes a plugin's PreMounting transition to mount its declared dependencies first.
		PrivateDependencyModuleNames.Add("GameFeatures");

		// EngineSettings: GameDefaultMap fallback when test author sets GameMode but not Map.
		PrivateDependencyModuleNames.Add("EngineSettings");

		bool bEnableModularTestRunner = Target.bBuildEditor || Target.Configuration != UnrealTargetConfiguration.Shipping;
		PublicDefinitions.Add("WITH_MODULAR_TEST_RUNNER=" + (bEnableModularTestRunner ? "1" : "0"));

		if (bEnableModularTestRunner)
		{
			// AutomationController: TickUntil pumps controller Tick to keep its safety valve quiet.
			PrivateDependencyModuleNames.Add("AutomationController");
		}

		// UnrealEd + MainFrame: in-process backend uses RequestPlaySession, gated on the editor main window existing.
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
			PrivateDependencyModuleNames.Add("MainFrame");

			// PythonScriptPlugin: worker pre-handshake pass executes companion Python tests so @unreal.uclass handlers exist before TryFindTypeSlow.
			PrivateDependencyModuleNames.Add("PythonScriptPlugin");
		}
	}
}
