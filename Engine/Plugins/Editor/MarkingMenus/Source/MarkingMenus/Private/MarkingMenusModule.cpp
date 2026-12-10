// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IMarkingMenusModule.h"

#include "CoreGlobals.h"
#include "CustomMenus/MarkingMenuCustomMenus.h"
#include "Customization/MarkingMenuUserSettingsCustomization.h"
#include "Delegates/Delegate.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/MarkingMenuInputProcessor.h"
#include "Input/SlateMarkingMenuInputHost.h"
#include "MarkingMenuSettings.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "Registry/MarkingMenuRegistry.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuOwner.h"
#include "ToolMenus.h"
#include "UObject/Class.h"
#include "UObject/UObjectBase.h"
#include "UObject/UObjectGlobals.h"

IMarkingMenusModule& IMarkingMenusModule::Get()
{
	return FModuleManager::LoadModuleChecked<IMarkingMenusModule>("MarkingMenus");
}

bool IMarkingMenusModule::IsAvailable()
{
	return FModuleManager::Get().IsModuleLoaded("MarkingMenus");
}

class FMarkingMenusModule : public IMarkingMenusModule
{
public:
	virtual void StartupModule() override
	{
		if (FSlateApplication::IsInitialized() && !IsRunningCommandlet())
		{
			Host = MakeShared<FSlateMarkingMenuInputHost>();
			Processor = MakeShared<FMarkingMenuInputProcessor>(Host.ToSharedRef(), Registry);
			FSlateApplication::Get().RegisterInputPreProcessor(Processor, EInputPreProcessorType::Editor);
		}

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyEditorModule.RegisterCustomClassLayout(UMarkingMenuUserSettings::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FMarkingMenuUserSettingsCustomization::MakeInstance));

		if (IsEngineStartupModuleLoadingComplete())
		{
			RegisterCustomMenusStartupCallback();
		}
		else
		{
			FCoreDelegates::OnAllModuleLoadingPhasesComplete.AddRaw(this, &FMarkingMenusModule::RegisterCustomMenusStartupCallback);
		}
	}

	virtual void ShutdownModule() override
	{
		FCoreDelegates::OnAllModuleLoadingPhasesComplete.RemoveAll(this);
		UToolMenus::UnRegisterStartupCallback(this);
		Registry->UnregisterOwner(UE::MarkingMenus::Private::CustomMenus::OwnerName.Resolve());

		// StaticClass() is unsafe once UObjects are torn down, as on editor exit.
		if (UObjectInitialized())
		{
			if (FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
			{
				PropertyEditorModule->UnregisterCustomClassLayout(UMarkingMenuUserSettings::StaticClass()->GetFName());
			}
		}

		// Destroying the processor does not close its menu, so an open overlay would stay in its window.
		if (Host.IsValid())
		{
			Host->HideMenuOverlay();
		}

		if (Processor.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().UnregisterInputPreProcessor(Processor);
		}

		Processor.Reset();
		Host.Reset();
	}

	virtual void RegisterContextProvider(FName InProviderName, TSharedRef<IMarkingMenuContextProvider> InProvider, int32 InPriority, FToolMenuOwner InOwner) override
	{
		Registry->RegisterContextProvider(InProviderName, MoveTemp(InProvider), InPriority, InOwner);
	}

	virtual void RegisterTrigger(const FMarkingMenuTrigger& InTrigger, FToolMenuOwner InOwner) override
	{
		Registry->RegisterTrigger(InTrigger, InOwner);
	}

	virtual void RegisterSuggestedCommandContext(FName InMenuName, FName InBindingContextName, FToolMenuOwner InOwner) override
	{
		Registry->RegisterSuggestedCommandContext(InMenuName, InBindingContextName, InOwner);
	}

	virtual void RegisterSubMenuTarget(FName InMenuName, FName InEntryName, FName InTargetMenuName, FToolMenuOwner InOwner) override
	{
		Registry->RegisterSubMenuTarget(InMenuName, InEntryName, InTargetMenuName, InOwner);
	}

	virtual void UnregisterOwner(FToolMenuOwner InOwner) override
	{
		Registry->UnregisterOwner(InOwner);
	}

	virtual FName FindSubMenuTarget(FName InMenuName, FName InEntryName) const override
	{
		return Registry->FindSubMenuTarget(InMenuName, InEntryName);
	}

	virtual TArray<FMarkingMenuTrigger> GetTriggers() const override
	{
		return Registry->GetTriggers();
	}

	virtual TArray<FName> GetSuggestedCommandContexts(FName InMenuName) const override
	{
		return Registry->GetSuggestedCommandContexts(InMenuName);
	}

	virtual TSharedPtr<const IMarkingMenuContextProvider> FindContextProvider(FName InProviderName) const override
	{
		return Registry->FindContextProvider(InProviderName);
	}

	virtual TArray<FName> GetContextProviderNames() const override
	{
		return Registry->GetContextProviderNames();
	}

private:
	/**
	 * Runs the first custom menu sync only after every startup module has loaded. Custom triggers then come after the
	 * built-in ones, so their order and ties never change between an edit and a restart.
	 */
	void RegisterCustomMenusStartupCallback()
	{
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMarkingMenusModule::SyncCustomMenusFromSettings));
	}

	void SyncCustomMenusFromSettings()
	{
		using namespace UE::MarkingMenus::Private::CustomMenus;

		SyncCustomMenus(*GetDefault<UMarkingMenuUserSettings>(), *this, FToolMenuOwner(OwnerName.Resolve()));
	}

	TSharedRef<FMarkingMenuRegistry> Registry = MakeShared<FMarkingMenuRegistry>();

	/** Both are null when Slate is not running, as in commandlets. */
	TSharedPtr<FSlateMarkingMenuInputHost> Host;
	TSharedPtr<FMarkingMenuInputProcessor> Processor;
};

IMPLEMENT_MODULE(FMarkingMenusModule, MarkingMenus)
