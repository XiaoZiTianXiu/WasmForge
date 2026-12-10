// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/IAssetProcessor.h"

namespace UE::SemanticSearch::Private
{

class FAudioAssetProcessor : public IAssetProcessor
{
public:
	// Must be created on the game thread
	FAudioAssetProcessor();

	constexpr virtual FStringView GetProcessSubBucketName() const override
	{
		return TEXTVIEW("FAudioProcessor");
	}

	// Thread safe
	virtual UClass& GetSupportedClass() const override;
	virtual bool SupportDerivedClasses() const override;
	virtual bool SupportsSlowPath() const override { return true; }
	
	virtual void GenerateCaptionRequest(const TSharedRef<const FAssetData>& InAsset, bool bUseSlowPath, DerivedData::FRequestOwner& RequestOwner, FOnRequestComplete OnRequestComplete) const override;
	virtual TSharedPtr<FJsonObject> GetMetadata(const TSharedRef<const FAssetData>& InAsset) const override;


private:
	// Cache the display values as those are not thread safe
	TMap<FString, FString> MetaDataValueStringToDisplayString;
};
	
}
