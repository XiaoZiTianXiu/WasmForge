// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Export/ExportProvenanceFeature.h"

#include "IAssetProvenanceModule.h"
#include "Settings/ProvenanceEditorWorkflowSettings.h"
#include "Settings/ProvenanceEditorWorkflowUserSettings.h"

namespace UE::AssetProvenanceEditorWorkflows
{
FExportProvenanceFeature::FExportProvenanceFeature()
	: ViewModel(
		MakeShared<FExportProvenanceViewModel>(
			AssetProvenance::IAssetProvenanceModule::Get(),
			AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess(),
			GetDefault<UProvenanceEditorWorkflowSettings>()->Export,
			*GetMutableDefault<UProvenanceEditorWorkflowUserSettings>()
		)
	)
	, NotificationView(ViewModel)
	, SidecarConflictView(ViewModel)
{
	Listener.OnAssetExported().AddSP(ViewModel, &FExportProvenanceViewModel::HandleAssetExported);
}
}
