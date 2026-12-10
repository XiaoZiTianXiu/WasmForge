// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDdcUtils.h"
#include "Cloud/MetaHumanCloudServicesSettings.h"

#include "DerivedDataCacheInterface.h"
#include "DerivedDataCache.h"
#include "DerivedDataCacheModule.h"
#include "DerivedDataCacheKey.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataRequestTypes.h"
#include "DerivedDataValueId.h"
#include "Settings/EditorProjectSettings.h"
#include "Memory/SharedBuffer.h"
#include "Async/Async.h"

namespace UE::MetaHuman
{
	bool CacheAvailable()
	{
		using namespace UE::DerivedData;
		return (TryGetCache() != nullptr);
	}

	void TryCacheFetchAsync(const FString& CacheKeyString, FOnFetchedCacheDataDelegate&& OnFetchedCacheDataDelegate)
	{
		check(OnFetchedCacheDataDelegate.IsBound());

		bool bCheckedCache = false;
		if (CacheAvailable())
		{
			// check the DDC for this texture data
			using namespace UE::DerivedData;
			if (ICache* Cache = TryGetCache())
			{
				bCheckedCache = true;
				AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [CacheKeyString, Cache, OnFetchedCacheDataDelegate = MoveTemp(OnFetchedCacheDataDelegate)]() mutable
					{
						const FValueId CacheKeyValueId = FValueId::FromName(CacheKeyString);
						FCacheKey CacheKey;
						static const TCHAR* MetaHumanCacheBucketName = TEXT("MetaHumanCloudServices");
						CacheKey.Bucket = FCacheBucket(MetaHumanCacheBucketName);
						CacheKey.Hash = FIoHash::HashBuffer(MakeMemoryView(FTCHARToUTF8(CacheKeyString)));
						// query either local or remote, we don't distinguish
						ECachePolicy QueryPolicy = ECachePolicy::Query;
						FCacheRecordPolicyBuilder PolicyBuilder(QueryPolicy);
						FCacheGetRequest Request;
						Request.Name = TEXT("MetaHumanServiceRequest");
						Request.Key = CacheKey;
						Request.Policy = PolicyBuilder.Build();

						FRequestOwner GetRequestOwner(EPriority::Blocking);
						Cache->Get(MakeArrayView(&Request, 1), GetRequestOwner,
							[&CacheKeyValueId, OnFetchedCacheDataDelegate=MoveTemp(OnFetchedCacheDataDelegate)](FCacheGetResponse&& Response) 
							{
								if (Response.Status == EStatus::Ok)
								{
									const FCompressedBuffer& CompressedBuffer = Response.Record.GetValue(CacheKeyValueId).GetData();
									OnFetchedCacheDataDelegate.ExecuteIfBound(CompressedBuffer.Decompress());
								}
								else
								{
									OnFetchedCacheDataDelegate.ExecuteIfBound({});
								}
							});
						GetRequestOwner.Wait();
					});
			}
		}
		
		if(!bCheckedCache)
		{
			OnFetchedCacheDataDelegate.ExecuteIfBound({});
		}
	}

	FSharedBuffer TryCacheFetch(const FString& CacheKeyString)
	{
		FSharedBuffer HighFrequencyDataBuffer;
		if (CacheAvailable())
		{
			// check the DDC for this texture data
			using namespace UE::DerivedData;
			if (ICache* Cache = TryGetCache())
			{
				const FValueId CacheKeyValueId = FValueId::FromName(CacheKeyString);

				FCacheKey CacheKey;
				static const TCHAR* MetaHumanCacheBucketName = TEXT("MetaHumanCloudServices");
				CacheKey.Bucket = FCacheBucket(MetaHumanCacheBucketName);
				CacheKey.Hash = FIoHash::HashBuffer(MakeMemoryView(FTCHARToUTF8(CacheKeyString)));

				// query either local or remote, we don't distinguish
				ECachePolicy QueryPolicy = ECachePolicy::Query;
				FCacheRecordPolicyBuilder PolicyBuilder(QueryPolicy);
				FCacheGetRequest Request;
				Request.Name = TEXT("MetaHumanServiceRequest");
				Request.Key = CacheKey;
				Request.Policy = PolicyBuilder.Build();

				FRequestOwner GetRequestOwner(EPriority::Blocking);
				Cache->Get(MakeArrayView(&Request, 1), GetRequestOwner,
					[&HighFrequencyDataBuffer, &CacheKeyValueId](FCacheGetResponse&& Response)
					{
						if (Response.Status == EStatus::Ok)
						{
							const FCompressedBuffer& CompressedBuffer = Response.Record.GetValue(CacheKeyValueId).GetData();
							HighFrequencyDataBuffer = CompressedBuffer.Decompress();
						}
					});
				GetRequestOwner.Wait();
			}
		}
		return HighFrequencyDataBuffer;
	}

	void UpdateCacheAsync(const FString& CacheKeyString, FSharedString InRequestName, FSharedBuffer InOutSharedBuffer)
	{
		const UMetaHumanCloudServicesSettings* Settings = GetDefault<UMetaHumanCloudServicesSettings>();
		using namespace UE::DerivedData;
		if (ICache* Cache = TryGetCache())
		{
			AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Cache, InOutSharedBuffer, CacheKeyString, InRequestName]()
				{
					const FValueId CacheKeyValueId = FValueId::FromName(CacheKeyString);
					FCacheKey CacheKey;
					CacheKey.Bucket = FCacheBucket(TEXT("MetaHumanCloudServices"));
					CacheKey.Hash = FIoHash::HashBuffer(MakeMemoryView(FTCHARToUTF8(CacheKeyString)));
					FCacheRecordBuilder RecordBuilder(CacheKey);
					FValue Value = FValue::Compress(InOutSharedBuffer);
					RecordBuilder.AddValue(CacheKeyValueId, Value);

					ECachePolicy StorePolicy = ECachePolicy::Default;
					FRequestOwner PutRequestOwner = FRequestOwner(EPriority::Normal);
					FCachePutRequest PutRequest = {
						InRequestName,
						RecordBuilder.Build(),
						StorePolicy
					};
					Cache->Put(MakeArrayView(&PutRequest, 1), PutRequestOwner, [](FCachePutResponse&& Response) {});
					PutRequestOwner.Wait();
				});
		}
	}
}