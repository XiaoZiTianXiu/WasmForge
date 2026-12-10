// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ActorLayerUtilities.h"
#include "ActorLayerPropertyTypeCustomization.h"

LLM_DEFINE_TAG(ActionLayerUtilities_ActorLayerUtilitiesEditor);

class FActorLayerUtilitiesEditorModule : public IModuleInterface
{
	FName ActorLayerTypeName;

	static TSharedRef<IPropertyTypeCustomization> MakeCustomization()
	{
		return MakeShared<FActorLayerPropertyTypeCustomization>();
	}

	virtual void StartupModule() override
	{
		LLM_SCOPE_BYTAG(ActionLayerUtilities_ActorLayerUtilitiesEditor);

		ActorLayerTypeName = FActorLayer::StaticStruct()->GetFName();

		FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyModule.RegisterCustomPropertyTypeLayout(ActorLayerTypeName, FOnGetPropertyTypeCustomizationInstance::CreateStatic(MakeCustomization));
	}

	virtual void ShutdownModule() override
	{
		LLM_SCOPE_BYTAG(ActionLayerUtilities_ActorLayerUtilitiesEditor);

		FPropertyEditorModule* PropertyModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor");

		if (PropertyModule && ActorLayerTypeName != NAME_None)
		{
			PropertyModule->UnregisterCustomPropertyTypeLayout(ActorLayerTypeName);
		}
	}

};


IMPLEMENT_MODULE(FActorLayerUtilitiesEditorModule, ActorLayerUtilitiesEditor)