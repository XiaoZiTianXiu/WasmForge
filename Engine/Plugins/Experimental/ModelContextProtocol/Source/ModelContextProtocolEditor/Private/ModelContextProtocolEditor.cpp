// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolEditor.h"
#include "ModelContextProtocolModalDialogPump.h"
#include "ModelContextProtocolSettingsCustomization.h"
#include "ModelContextProtocolSelectionResourceProvider.h"

#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"

#include "CoreGlobals.h"
#include "PropertyEditorModule.h"
#include "UObject/UObjectBase.h"

#define LOCTEXT_NAMESPACE "FModelContextProtocolEditorModule"

FModelContextProtocolEditorModule::FModelContextProtocolEditorModule() = default;
FModelContextProtocolEditorModule::~FModelContextProtocolEditorModule() = default;

void FModelContextProtocolEditorModule::StartupModule()
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditorModule.RegisterCustomClassLayout(
		UModelContextProtocolSettings::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FModelContextProtocolSettingsCustomization::MakeInstance));
	PropertyEditorModule.NotifyCustomizationModuleChanged();

	ModalDialogPump = MakeUnique<FModelContextProtocolModalDialogPump>(&FModelContextProtocolEditorModule::TickServerDuringModalLoop);
	SelectionResourceProvider = MakeShared<FModelContextProtocolSelectionResourceProvider>();
	IModelContextProtocolModule::GetChecked().AddResourceProvider(SelectionResourceProvider.ToSharedRef());
}

void FModelContextProtocolEditorModule::TickServerDuringModalLoop(float DeltaTime)
{
	// Not cached: the runtime module can destroy or replace the server at any time.
	if (IModelContextProtocolModule* ModelContextProtocolModule = IModelContextProtocolModule::Get())
	{
		if (FModelContextProtocolServer* Server = ModelContextProtocolModule->GetServer())
		{
			Server->TickDuringModalLoop(DeltaTime);
		}
	}
}

void FModelContextProtocolEditorModule::ShutdownModule()
{
	ModalDialogPump.Reset();
	if (SelectionResourceProvider.IsValid())
	{
		if (IModelContextProtocolModule* Module = IModelContextProtocolModule::Get())
		{
			Module->RemoveResourceProvider(SelectionResourceProvider.ToSharedRef());
		}
		SelectionResourceProvider.Reset();
	}

	if (UObjectInitialized() && !IsEngineExitRequested() && FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
	{
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyEditorModule.UnregisterCustomClassLayout(UModelContextProtocolSettings::StaticClass()->GetFName());
		PropertyEditorModule.NotifyCustomizationModuleChanged();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FModelContextProtocolEditorModule, ModelContextProtocolEditor)
