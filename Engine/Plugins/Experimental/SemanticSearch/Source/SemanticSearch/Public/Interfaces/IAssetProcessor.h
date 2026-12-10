// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "HybridSearchIndex.h"
#include "Interfaces/IEmbeddingProvider.h"
#include "Misc/Guid.h"
#include "Serialization/MemoryHasher.h"
#include "Templates/Function.h"

class UClass;
struct FAssetData;


namespace UE::DerivedData
{
	class FRequestOwner;
}

namespace UE::SemanticSearch
{
struct FCaptionRequest;

/**
 * Processor-generated caption-request result. On success, bHasGeneratedCaptionRequest=true and Reason=None.
 * On failure, bHasGeneratedCaptionRequest=false and Reason classifies the failure:
 * - PreProcessor: thumbnail missing, unsupported media format, etc. Permanent.
 * - Provider:     reserved; processors normally only emit PreProcessor failures.
 */
using FOnRequestComplete = TUniqueFunction<void(bool bHasGeneratedCaptionRequest, FCaptionRequest&& CaptionRequest, FString&& ErrorMessage, EAssetIndexFailureReason Reason)>;

class IAssetProcessor
{
public:

	/**
	 * Used to separate the generated data into their own bucket
	 * Use using the name of your type is acceptable value if it is unique
	 */
	constexpr virtual FStringView GetProcessSubBucketName() const = 0;

	virtual UClass& GetSupportedClass() const = 0;
	virtual bool SupportDerivedClasses() const = 0;
	
	/** Returns structured metadata for the asset. Called from GenerateCaptionRequest. */
	virtual TSharedPtr<FJsonObject> GetMetadata(const TSharedRef<const FAssetData>& InAsset) const = 0;

	/** Bump this to invalidate previously cached derived data. */
	virtual int32 GetRevision() const { return 1; }

	virtual bool GenerateAssetHash(const FAssetData& Asset, FMemoryHasherBlake3& InHasher) const;

	/**
	 * Whether this processor supports load based slow-path
	 */
	virtual bool SupportsSlowPath() const { return false; }

	/**
	 * Pre-load validation hook. Called on the game thread BEFORE the slow path's LoadObject. If this
	 * returns false, the slow path skips the load and reports a PreProcessor failure, with OutError
	 * populated for logging.
	 *
	 * Default implementation: reject assets whose class can't be resolved in memory (FindObject on
	 * AssetClassPath returns null). This catches native subclasses defined in unloaded modules and
	 * BP-generated `_C` classes whose owning BP isn't loaded — loading either would either return
	 * null or fatally assert inside FLinkerLoad::Preload. Override to add type-specific checks.
	 */
	virtual bool CanLoadAsset(const FAssetData& InAsset, FString& OutError) const;
	virtual void GenerateCaptionRequest(const TSharedRef<const FAssetData>& InAsset, bool bUseSlowPath, DerivedData::FRequestOwner& RequestOwner, FOnRequestComplete OnRequestComplete) const = 0;

	virtual ~IAssetProcessor() = default;
};

}