// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureDataEditorModule.h"

#include "DeferredObjectDirtier.h"

#include "PropertyEditorModule.h"

#include "CaptureMetadata.h"
#include "Customizations/CaptureMetadataCustomization.h"

#include "Modules/ModuleManager.h"

void FCaptureDataEditorModule::StartupModule()
{
	CaptureMetadataName = UCaptureMetadata::StaticClass()->GetFName();
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	PropertyEditorModule.RegisterCustomClassLayout(CaptureMetadataName,
												   FOnGetDetailCustomizationInstance::CreateStatic(&FCaptureMetadataCustomization::MakeInstance));
}

void FCaptureDataEditorModule::ShutdownModule()
{
	if (FPropertyEditorModule* PropertyEditorModule = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		PropertyEditorModule->UnregisterCustomClassLayout(CaptureMetadataName);
	}
}

void FCaptureDataEditorModule::DeferMarkDirty(TWeakObjectPtr<UObject> InObject)
{
	using namespace UE::CaptureManager;
	
	FDeferredObjectDirtier& ObjectDirtier = FDeferredObjectDirtier::Get();
	ObjectDirtier.Enqueue(MoveTemp(InObject));
}

IMPLEMENT_MODULE(FCaptureDataEditorModule, CaptureDataEditor)