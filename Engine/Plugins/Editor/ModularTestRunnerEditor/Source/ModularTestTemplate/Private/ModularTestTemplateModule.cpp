// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestTemplateModule.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Features/EditorFeatures.h"
#include "Features/IModularFeatures.h"
#include "Features/IPluginsEditorFeature.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PluginDescriptor.h"

#define LOCTEXT_NAMESPACE "ModularTestTemplate"

namespace
{
	struct FModularTestPluginTemplateDescription : FPluginTemplateDescription
	{
		using FPluginTemplateDescription::FPluginTemplateDescription;

		virtual void CustomizeDescriptorBeforeCreation(FPluginDescriptor& Descriptor) override
		{
			Descriptor.Category = TEXT("Testing");
			Descriptor.EnabledByDefault = EPluginEnabledByDefault::Disabled;
			Descriptor.bExplicitlyLoaded = true;
			Descriptor.bCanContainContent = true;

			if (Descriptor.Modules.IsEmpty())
			{
				Descriptor.Modules.Emplace(FName(*Descriptor.FriendlyName), EHostType::DeveloperTool, ELoadingPhase::Default);
			}

			// DeveloperTool gates on bBuildDeveloperTools, not configuration, so Shipping needs an explicit deny
			for (FModuleDescriptor& Module : Descriptor.Modules)
			{
				Module.TargetConfigurationDenyList.AddUnique(EBuildConfiguration::Shipping);
			}

			FPluginReferenceDescriptor& MtfRef = Descriptor.Plugins.AddDefaulted_GetRef();
			MtfRef.Name = TEXT("ModularTestFramework");
			MtfRef.bEnabled = true;

			// "TestPlugin": true (the bEnableAllTestPlugins sweep compiles it; FPluginDescriptor has no field for it)
			Descriptor.AdditionalFieldsToWrite.Add(TEXT("TestPlugin"), MakeShared<FJsonValueBoolean>(true));

			// "TestConfig": { "TestPlugin": "<PluginName>" }
			TSharedRef<FJsonObject> TestConfig = MakeShared<FJsonObject>();
			TestConfig->SetStringField(TEXT("TestPlugin"), Descriptor.FriendlyName);
			Descriptor.AdditionalFieldsToWrite.Add(TEXT("TestConfig"), MakeShared<FJsonValueObject>(TestConfig));
		}
	};
}

void FModularTestTemplateModule::StartupModule()
{
#if WITH_MODULAR_TEST_RUNNER
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ModularTestRunnerEditor"));
	if (!Plugin.IsValid())
	{
		return;
	}

	if (IModularFeatures::Get().IsModularFeatureAvailable(EditorFeatures::PluginsEditor))
	{
		const FString TemplatePath = Plugin->GetBaseDir() / TEXT("Templates") / TEXT("ModularTestPlugin");

		if (FPaths::DirectoryExists(TemplatePath))
		{
			MTFPluginTemplate = MakeShared<FModularTestPluginTemplateDescription>(
				LOCTEXT("MTFTestPluginName", "Modular Test Plugin"),
				LOCTEXT("MTFTestPluginDesc", "Create a Modular Test Framework test plugin."),
				TemplatePath,
				/*bCanContainContent=*/ true,
				EHostType::DeveloperTool,
				ELoadingPhase::Default,
				/*bSupportsContentOnlyProjects=*/ false);

			MTFPluginTemplate->SortPriority = 5;
			MTFPluginTemplate->bCanBePlacedInEngine = false;

			IPluginsEditorFeature& PluginEditor = IModularFeatures::Get().GetModularFeature<IPluginsEditorFeature>(EditorFeatures::PluginsEditor);
			PluginEditor.RegisterPluginTemplate(MTFPluginTemplate.ToSharedRef());
		}
	}
#endif
}

void FModularTestTemplateModule::ShutdownModule()
{
#if WITH_MODULAR_TEST_RUNNER
	if (MTFPluginTemplate.IsValid() && IModularFeatures::Get().IsModularFeatureAvailable(EditorFeatures::PluginsEditor))
	{
		IPluginsEditorFeature& PluginEditor = IModularFeatures::Get().GetModularFeature<IPluginsEditorFeature>(EditorFeatures::PluginsEditor);
		PluginEditor.UnregisterPluginTemplate(MTFPluginTemplate.ToSharedRef());
		MTFPluginTemplate.Reset();
	}
#endif
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FModularTestTemplateModule, ModularTestTemplate)
