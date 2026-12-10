// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/UnrealTemplate.h"

class UFactory;
class UObject;

namespace UE::AssetProvenanceEditorWorkflows
{
class FImportedAssetProvenanceUpdater;

/**
 * Hands every asset an import creates or updates to the updater, along with the file it was imported from.
 *
 * Covers legacy factories and Interchange, imports and reimports alike, because UImportSubsystem broadcasts each of them.
 */
class FPostImportListener : public FNoncopyable
{
public:

	/** @param InUpdater Must outlive this. Listens only if UImportSubsystem already exists, i.e. the editor engine is initialized. */
	explicit FPostImportListener(FImportedAssetProvenanceUpdater& InUpdater UE_LIFETIMEBOUND);
	~FPostImportListener();

private:

	FImportedAssetProvenanceUpdater& Updater;

	void OnAssetPostImport(UFactory* InFactory, UObject* InCreatedObject);
};
}
