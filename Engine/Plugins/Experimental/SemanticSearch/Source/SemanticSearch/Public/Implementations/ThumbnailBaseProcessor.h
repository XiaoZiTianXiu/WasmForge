// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/IAssetProcessor.h"
#include "Interfaces/IEmbeddingProvider.h"

#include "Serialization/MemoryHasher.h"
#include "Templates/SharedPointer.h"

class FJsonObject;
class FObjectThumbnail;
class UObject;
struct FAssetData;

namespace UE::SemanticSearch
{

/**
 * Load the on-disk cached package thumbnail for an asset and pack it as an FAssetMedia
 * (compressed bytes + MIME type).
 */
SEMANTICSEARCH_API bool LoadPackageThumbnail(const FAssetData& AssetData, FAssetMedia& OutMedia, FString& OutError);

/**
 * Reusable base class for asset processors that operate via on-disk thumbnails.
 */
class FThumbnailBaseAssetProcessor : public IAssetProcessor
{
public:
	virtual bool SupportsSlowPath() const override { return true; }
	virtual void GenerateCaptionRequest(const TSharedRef<const FAssetData>& InAsset, bool bUseSlowPath, DerivedData::FRequestOwner& RequestOwner, FOnRequestComplete OnRequestComplete) const override;

protected:
	/**
	 * Hook for derived classes to perform asset-class-specific preparation before the slow-path render.
	 * The default no-op is sufficient for assets whose thumbnail render only depends on
	 * FAssetCompilingManager-driven async work. Blueprints override this to drive UBP compilation.
	 *
	 * Always called on the game thread inside the slow-path branch.
	 */
	virtual void PrepareAssetForSlowPathRender(UObject* Asset) const {}
};

}
