// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComputeFramework/EditableComputeGraph.h"
#include "ComputeFramework/KernelPinCustomization.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"

class FEditableComputeGraphEditorModule : public IModuleInterface
{
public:
	void StartupModule() override
	{
		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyModule.RegisterCustomPropertyTypeLayout("KernelPin", FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FKernelPinCustomization::MakeInstance));
	}

	void ShutdownModule() override
	{
		if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
		{
			FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
			PropertyModule.UnregisterCustomPropertyTypeLayout("KernelPin");
		}
	}
};

IMPLEMENT_MODULE(FEditableComputeGraphEditorModule, EditableComputeGraphEditor)
