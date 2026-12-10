// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ILocalizableMessageModule.h"
#include "LocalizableMessageProcessor.h"
#include "LocalizableMessageTypes.h"
#include "Modules/ModuleManager.h"

class FLocalizableMessageModule : public ILocalizableMessageModule
{
public:

	/** IModuleInterface implementation */
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	virtual FLocalizableMessageProcessor& GetLocalizableMessageProcessor() override { return LocalizableMessageProcessor; }

private:

	FLocalizableMessageProcessor LocalizableMessageProcessor;
};

void FLocalizableMessageModule::StartupModule()
{
	LocalizableMessageTypes::RegisterTypes();
}

void FLocalizableMessageModule::ShutdownModule()
{
	LocalizableMessageTypes::UnregisterTypes();
}

ILocalizableMessageModule& ILocalizableMessageModule::Get()
{
	ILocalizableMessageModule* VerseModule;
	UE_AUTORTFM_OPEN{ VerseModule = &FModuleManager::LoadModuleChecked<FLocalizableMessageModule>(TEXT("LocalizableMessage")); };
	return *VerseModule;
}

IMPLEMENT_MODULE(FLocalizableMessageModule, LocalizableMessage)
