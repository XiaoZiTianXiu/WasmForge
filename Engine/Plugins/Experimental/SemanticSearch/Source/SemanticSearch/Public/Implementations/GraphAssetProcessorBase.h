// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/IAssetProcessor.h"

#include "Templates/SharedPointer.h"

class FJsonObject;
struct FAssetData;

namespace UE::DerivedData
{
	class FRequestOwner;
}

namespace UE::SemanticSearch
{

// Base for processors that caption an asset via a single structural JSON document
// (e.g. PCG / Blueprint / Dataflow graph topology). The JSON is sent as the primary
// content in FCaptionRequest::AssetMedia (MIME application/json), not as Metadata.
class FGraphAssetProcessorBase : public IAssetProcessor
{
public:
	// Called on the game thread. Return null or empty to fail with PreProcessor.
	virtual TSharedPtr<FJsonObject> GetGraphJson(const TSharedRef<const FAssetData>& InAsset) const = 0;

	virtual void GenerateCaptionRequest(const TSharedRef<const FAssetData>& InAsset, bool bUseSlowPath, DerivedData::FRequestOwner& RequestOwner, FOnRequestComplete OnRequestComplete) const override;

	virtual TSharedPtr<FJsonObject> GetMetadata(const TSharedRef<const FAssetData>& InAsset) const override { return nullptr; }
};

}
