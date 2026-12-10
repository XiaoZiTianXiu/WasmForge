// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Import/PostImportListener.h"

#include "Editor.h"
#include "Import/ImportedAssetProvenanceUpdater.h"
#include "Import/ImportSourceFile.h"
#include "Subsystems/ImportSubsystem.h"

namespace UE::AssetProvenanceEditorWorkflows
{
FPostImportListener::FPostImportListener(FImportedAssetProvenanceUpdater& InUpdater)
	: Updater(InUpdater)
{
	// Null outside the editor proper, e.g. in -game, where nothing is imported.
	UImportSubsystem* const ImportSubsystem = GEditor ? GEditor->GetEditorSubsystem<UImportSubsystem>() : nullptr;
	if (ImportSubsystem)
	{
		ImportSubsystem->OnAssetPostImport.AddRaw(this, &FPostImportListener::OnAssetPostImport);
	}
}

FPostImportListener::~FPostImportListener()
{
	// GEditor may already be gone when the module shuts down, and its subsystems with it.
	UImportSubsystem* const ImportSubsystem = GEditor ? GEditor->GetEditorSubsystem<UImportSubsystem>() : nullptr;
	if (ImportSubsystem)
	{
		ImportSubsystem->OnAssetPostImport.RemoveAll(this);
	}
}

void FPostImportListener::OnAssetPostImport(UFactory* InFactory, UObject* InCreatedObject)
{
	// Null when the import failed or was cancelled.
	if (!InCreatedObject)
	{
		return;
	}

	const TOptional<FString> SourceFile = ResolveImportSourceFile(InFactory, *InCreatedObject);
	Updater.UpdateImportedAsset(*InCreatedObject, SourceFile);
}
}
