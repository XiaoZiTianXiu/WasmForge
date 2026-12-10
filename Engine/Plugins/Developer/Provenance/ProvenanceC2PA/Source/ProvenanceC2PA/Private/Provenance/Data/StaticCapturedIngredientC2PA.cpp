// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/StaticCapturedIngredientC2PA.h"

namespace UE::ProvenanceC2PA
{
FStaticCapturedIngredientC2PA::FStaticCapturedIngredientC2PA(FSharedBuffer InExportData)
	: ExportData(MoveTemp(InExportData))
{
}

bool FStaticCapturedIngredientC2PA::IsStale() const
{
	return false;
}

TArray<uint8> FStaticCapturedIngredientC2PA::GetExportData() const
{
	return TArray<uint8>(static_cast<const uint8*>(ExportData.GetData()), ExportData.GetSize());
}
}
