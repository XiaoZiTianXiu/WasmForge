// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProvenanceUIModule.h"

#include "IAssetProvenanceModule.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Provenance/Settings/SensitiveDataSettings.h"
#include "Settings/SensitiveDataSettingsCustomization.h"

namespace UE::AssetProvenanceUI::ModuleDetail
{
constexpr const TCHAR* PropertyEditorModuleName = TEXT("PropertyEditor");
}

namespace UE::AssetProvenanceUI
{
void FAssetProvenanceUIModule::StartupModule()
{
	App = MakeUnique<FUnrealAssetProvenanceApp>(AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess());
	ProvenanceViewerMenu = MakeUnique<FProvenanceViewerMenuManager>();
	ProvenanceTestContextMenu = MakeUnique<FProvenanceTestContextMenuManager>();
	GenerativeAIBadge = MakeUnique<FGenerativeAIBadge>();

	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(ModuleDetail::PropertyEditorModuleName);
	PropertyEditor.RegisterCustomPropertyTypeLayout(
		FAssetProvenance_SensitiveDataSettings::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSensitiveDataSettingsCustomization::MakeInstance)
		);
}

void FAssetProvenanceUIModule::ShutdownModule()
{
	FPropertyEditorModule* const PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(ModuleDetail::PropertyEditorModuleName);
	if (UObjectInitialized() && !IsEngineExitRequested() && PropertyEditor)
	{
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FAssetProvenance_SensitiveDataSettings::StaticStruct()->GetFName());
	}

	GenerativeAIBadge.Reset();
	ProvenanceTestContextMenu.Reset();
	ProvenanceViewerMenu.Reset();
	App.Reset();
}

IMPLEMENT_MODULE(FAssetProvenanceUIModule, AssetProvenanceUI)
}
