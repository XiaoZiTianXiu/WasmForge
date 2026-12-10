// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Memory/SharedBuffer.h"
#include "Provenance/Data/Unreal/ICapturedIngredient.h"

namespace UE::ProvenanceC2PA
{
/**
 * A captured ingredient that never goes stale, for content read once from a file and never edited afterward.
 *
 * @see FContentFileProvenanceC2PA::CaptureAsIngredient, which is what produces one. Unlike FCapturedIngredientC2PA,
 * there is no working manifest here that could move the source on, so nothing needs to track that.
 */
class FStaticCapturedIngredientC2PA : public AssetProvenance::ICapturedIngredient
{
public:

	explicit FStaticCapturedIngredientC2PA(FSharedBuffer InExportData);

	virtual bool IsStale() const override;
	virtual TArray<uint8> GetExportData() const override;

private:

	FSharedBuffer ExportData;
};
}
