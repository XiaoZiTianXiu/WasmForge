// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API USDSTAGEIMPORTER_API

struct FUsdStageImportContext;

class UUsdStageImporter
{
public:
	UE_API void ImportFromFile(FUsdStageImportContext& ImportContext);

	UE_API bool ReimportSingleAsset(
		FUsdStageImportContext& ImportContext,
		UObject* OriginalAsset,
		const FString& OriginalPrimPath,
		UObject*& OutReimportedAsset
	);
};

#undef UE_API
