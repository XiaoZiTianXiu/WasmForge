// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Export/ExportProvenanceFeature.h"
#include "IAssetProvenanceEditorWorkflowsModule.h"
#include "Import/ImportProvenanceWorkflow.h"
#include "Signing/DefaultSigningSetUpNotifier.h"
#include "Templates/UniquePtr.h"

namespace UE::AssetProvenanceEditorWorkflows
{
class FAssetProvenanceEditorWorkflowsModule : public IAssetProvenanceEditorWorkflowsModule
{
public:

	//~ Begin IModuleInterface Interface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface Interface

private:

	/** Attaches the provenance of imported files to the assets made from them. */
	TUniquePtr<FImportProvenanceWorkflow> ImportProvenanceWorkflow;

	/** Writes the provenance of exported assets into, or next to, the exported files. */
	TUniquePtr<FExportProvenanceFeature> ExportProvenanceFeature;

	/** Tells the user when signing was set up with generated credentials. */
	TUniquePtr<FDefaultSigningSetUpNotifier> DefaultSigningSetUpNotifier;

	/** Creates the workflows. They need the editor engine, which may be initialized before or after this module starts up. */
	void OnPostEngineInit();
};
}
