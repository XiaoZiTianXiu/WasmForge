// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Implementations/ThumbnailBaseProcessor.h"

namespace UE::SemanticSearch::Private
{

class FMaterialProcessor : public FThumbnailBaseAssetProcessor
{
public:
	// Must be created on the game thread
	FMaterialProcessor();

	constexpr virtual FStringView GetProcessSubBucketName() const override
	{
		return TEXTVIEW("FMaterialProcessor");
	}

	// Thread safe
	virtual UClass& GetSupportedClass() const override;
	virtual bool SupportDerivedClasses() const override;

	virtual TSharedPtr<FJsonObject> GetMetadata(const TSharedRef<const FAssetData>& InAsset) const override;

private:
	FString DecodeShadingModelsBitmask(const FString& BitmaskStr) const;

	// Cache the display values as those are not thread safe
	TMap<FString, FString> MetaDataValueStringToDisplayString;

	// Cache of EMaterialShadingModel index to name string — reflection data is not thread safe
	TArray<FString> ShadingModelIndexToName;
};

}
