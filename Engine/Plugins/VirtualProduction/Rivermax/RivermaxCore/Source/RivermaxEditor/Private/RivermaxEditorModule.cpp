// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RivermaxEditorModule.h"

#include "Customizations/RivermaxSettingsDetailsCustomization.h"
#include "PropertyEditorModule.h"
#include "RivermaxSettings.h"


void FRivermaxEditorModule::StartupModule()
{
	FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");

	const auto AddCustomization = [&PropertyModule, this](const FName ClassName, FOnGetDetailCustomizationInstance Customizor)
	{
		PropertyModule.RegisterCustomClassLayout(ClassName, Customizor);
		CustomizedClasses.Add(ClassName);
	};

	AddCustomization(URivermaxSettings::StaticClass()->GetFName(), FOnGetDetailCustomizationInstance::CreateStatic(&FRivermaxSettingsDetailsCustomization::MakeInstance));
}

void FRivermaxEditorModule::ShutdownModule()
{
	FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor");
	if (PropertyModule)
	{
		for (FName ClassName : CustomizedClasses)
		{
			PropertyModule->UnregisterCustomClassLayout(ClassName);
		}
	}
}

IMPLEMENT_MODULE(FRivermaxEditorModule, RivermaxEditor);
