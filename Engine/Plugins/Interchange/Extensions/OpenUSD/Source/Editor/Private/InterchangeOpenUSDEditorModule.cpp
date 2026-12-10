// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeOpenUSDEditorModule.h"

#include "Engine/Engine.h"
#include "InterchangeManager.h"
#include "InterchangeUsdTranslatorSettingsCustomization.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"

void FInterchangeOpenUSDEditorModule::StartupModule()
{
	using namespace UE::Interchange;
	auto RegisterItems = []()
	{
		// Translator settings customizations
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
		PropertyModule.RegisterCustomClassLayout(
			TEXT("InterchangeUsdTranslatorSettings"),
			FOnGetDetailCustomizationInstance::CreateStatic(&FInterchangeUsdTranslatorSettingsCustomization::MakeInstance)
		);
	};
	if (GEngine)
	{
		RegisterItems();
	}
	else
	{
		FCoreDelegates::GetOnPostEngineInit().AddLambda(RegisterItems);
	}
}
void FInterchangeOpenUSDEditorModule::ShutdownModule()
{
	//Translator settings customizations
	if (FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
	{
		PropertyModule->UnregisterCustomClassLayout(TEXT("InterchangeUsdTranslatorSettings"));
	}
}

IMPLEMENT_MODULE(FInterchangeOpenUSDEditorModule, InterchangeOpenUSDEditor)