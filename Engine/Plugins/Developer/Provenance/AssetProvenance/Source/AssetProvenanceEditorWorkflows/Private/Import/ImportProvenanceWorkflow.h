// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Import/ImportedAssetProvenanceUpdater.h"
#include "Import/PostImportListener.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenanceEditorWorkflows
{
/**
 * Attaches the provenance of imported files to the assets made from them, for as long as it exists.
 *
 * Owns every part of the import workflow and hands each its dependencies. Construct only once the editor engine is
 * initialized, because UImportSubsystem does not exist before that.
 * @see UProvenanceEditorWorkflowSettings for what an import does to an asset's provenance.
 */
class FImportProvenanceWorkflow : public FNoncopyable
{
public:

	FImportProvenanceWorkflow();

private:

	FImportedAssetProvenanceUpdater Updater;

	/** Refers to Updater, so it is declared after it. */
	FPostImportListener Listener;
};
}
