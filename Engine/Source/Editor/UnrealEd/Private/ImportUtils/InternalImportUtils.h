// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	InternalImportUtils.h: Internal import utils functions.
=============================================================================*/

#pragma once

#include "Containers/Map.h"

class FName;
class FString;
class UAssetImportData;
class UObject;

namespace InternalImportUtils
{
	/**
	 * Returns true if the asset was imported with FBX importer and is using the "Material Slot Name Workflow".
	 */
	bool IsUsingMaterialSlotNameWorkflow(UAssetImportData* AssetImportData);

	/**
	 * Add and override the values of ExistingUMetaDataTagValues metadata map in the TargetObject package. 
	 * The existing metadata in the package are not removed.
	 */
	void RestoreMetaData(UObject* TargetObject, const TMap<FName, FString>& ExistingUMetaDataTagValues);
}
