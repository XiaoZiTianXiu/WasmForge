// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineBatchImportSettings.h"
#include "AnimGenOfflineBatchImporter.h"

UAnimGenOfflineBatchImporter* UAnimGenOfflineBatchImportSettings::GetImporter() const
{
	return Importer.Get();
}

void UAnimGenOfflineBatchImportSettings::SetImporter(UAnimGenOfflineBatchImporter* NewImporter)
{
	Importer = NewImporter;
}

bool UAnimGenOfflineBatchImportSettings::IsReadyToImport() const
{
	return Importer && Importer->IsReadyToImport();
}
