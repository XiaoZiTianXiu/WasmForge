// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/IEmbeddingProvider.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "SemanticHttpUtils.h"

namespace UE::SemanticSearch::Private
{

/** Configuration for Loci embedding/captioning services, loaded from SemanticSearch.json. */
struct FLociEmbeddingConfig
{
	FString EmbedURL;
	FString CaptionURL;
	int32 EmbeddingDimension = 0;
	FString CaptionModelVersion;
	FString EmbeddingModelVersion;
	TMap<FString, FString> Models;

	/** Compute a hash from the embedding model version and dimension. */
	uint32 GetHash() const;
};

/**
 *  Embedding provider that communicates with Epic-internal MLS backend services
 *
 *  GenerateCaptionAsync   -> POST caption_url  (multipart/form-data)
 *  GenerateEmbeddingAsync -> POST embed_url    (application/json)
 */
class FLociEmbeddingProvider : public IEmbeddingProvider
{
public:
	FLociEmbeddingProvider();

	virtual int32 GetEmbeddingDimension() const override;
	virtual void GenerateCaptionAsync(FCaptionRequest&& Request, FOnCaptionComplete&& OnComplete, DerivedData::FRequestOwner* RequestOwner) override;
	virtual void GenerateEmbeddingAsync(const FStringView Text, FOnEmbeddingComplete&& OnComplete, DerivedData::FRequestOwner* RequestOwner) override;

	/** Returns a hash derived from the embedding model version and dimension. */
	uint32 GetConfigHash() const override;

	/** Cancel all pending requests in both caption and embedding queues. */
	void CancelAllPendingRequests() override;

private:
	/** Build multipart/form-data body.*/
	TArray<uint8> BuildMultipartBody(const FCaptionRequest& Request, FString& OutBoundary) const;

	static constexpr const TCHAR* TaskPreset = TEXT("UE_ASSET_TAG_AND_CAPTION_V1");

	FLociEmbeddingConfig Config;
	FSemanticHttpClient HttpClient;
};
}
