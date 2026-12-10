// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Import/ImportProvenanceWorkflow.h"

#include "IAssetProvenanceModule.h"
#include "Settings/ProvenanceEditorWorkflowSettings.h"

namespace UE::AssetProvenanceEditorWorkflows
{
FImportProvenanceWorkflow::FImportProvenanceWorkflow()
	: Updater(
		AssetProvenance::IAssetProvenanceModule::Get(),
		AssetProvenance::IAssetProvenanceModule::Get().GetProvenanceAccess(),
		GetDefault<UProvenanceEditorWorkflowSettings>()->Import
		)
	, Listener(Updater)
{
}
}
