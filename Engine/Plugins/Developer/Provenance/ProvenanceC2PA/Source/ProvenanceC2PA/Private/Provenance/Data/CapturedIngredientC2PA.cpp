// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/CapturedIngredientC2PA.h"

namespace UE::ProvenanceC2PA
{
FCapturedIngredientC2PA::FCapturedIngredientC2PA(const TArray<uint8>& InExportData, TWeakPtr<bool> InFreshnessFlag)
	: ExportData(&InExportData)
	, FreshnessFlag(MoveTemp(InFreshnessFlag))
{
}

bool FCapturedIngredientC2PA::IsStale() const
{
	const TSharedPtr<bool> Pinned = FreshnessFlag.Pin();
	return !Pinned.IsValid() || !*Pinned;
}

TArray<uint8> FCapturedIngredientC2PA::GetExportData() const
{
	return IsStale() ? TArray<uint8>() : *ExportData;
}
}
