// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

#include "GaussianSplatDerivedData.h"
#include "DerivedDataCache.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataValueId.h"
#include "DerivedDataRequest.h"
#include "DerivedDataRequestOwner.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryWriter.h"

#include <limits>

namespace GaussianSplat::DerivedData::Tests
{
	using namespace UE::DerivedData;

	// Keep cache failure tests deterministic and independent of shared cache availability.
	class FMemoryCache : public ICache
	{
	public:
		TMap<FCacheKey, FCacheRecord> Records;
		bool bFailWrites = false;
		bool bFailReads = false;
		int32 NumReads = 0;
		int32 NumWrites = 0;

		virtual void Put(TConstArrayView<FCachePutRequest> Requests, IRequestOwner&, FOnCachePutComplete&& OnComplete) override
		{
			for (const FCachePutRequest& Request : Requests)
			{
				++NumWrites;
				if (!bFailWrites)
				{
					Records.Add(Request.Record.GetKey(), Request.Record);
				}
				if (OnComplete)
				{
					OnComplete(Request.MakeResponse(bFailWrites ? EStatus::Error : EStatus::Ok));
				}
			}
		}

		virtual void Get(TConstArrayView<FCacheGetRequest> Requests, IRequestOwner&, FOnCacheGetComplete&& OnComplete) override
		{
			for (const FCacheGetRequest& Request : Requests)
			{
				++NumReads;
				const FCacheRecord* Record = Records.Find(Request.Key);
				FCacheGetResponse Response = Request.MakeResponse(Record && !bFailReads ? EStatus::Ok : EStatus::Error);
				if (Record)
				{
					Response.Record = *Record;
				}
				OnComplete(MoveTemp(Response));
			}
		}

		virtual void PutValue(TConstArrayView<FCachePutValueRequest>, IRequestOwner&, FOnCachePutValueComplete&&) override { checkNoEntry(); }
		virtual void GetValue(TConstArrayView<FCacheGetValueRequest>, IRequestOwner&, FOnCacheGetValueComplete&&) override { checkNoEntry(); }
		virtual void GetChunks(TConstArrayView<FCacheGetChunkRequest>, IRequestOwner&, FOnCacheGetChunkComplete&&) override { checkNoEntry(); }
		virtual ICacheStoreMaintainer& GetMaintainer() override { return GetCache().GetMaintainer(); }
		virtual void SetShuttingDown() override {}
		virtual void WaitForIdle() override {}
	};

	class FDeferredMemoryCache : public FMemoryCache
	{
	public:
		class FPendingPut : public FRequestBase
		{
		public:
			FDeferredMemoryCache& Cache;
			IRequestOwner& Owner;
			FCachePutRequest Request;
			FOnCachePutComplete OnComplete;
			bool bComplete = false;

			FPendingPut(FDeferredMemoryCache& InCache, IRequestOwner& InOwner, const FCachePutRequest& InRequest,
				FOnCachePutComplete&& InOnComplete)
				: Cache(InCache), Owner(InOwner), Request(InRequest), OnComplete(MoveTemp(InOnComplete))
			{
			}

			void Complete(EStatus Status)
			{
				if (bComplete)
				{
					return;
				}

				bComplete = true;
				if (Status == EStatus::Ok)
				{
					Cache.Records.Add(Request.Record.GetKey(), Request.Record);
				}

				Owner.End(this, MoveTemp(OnComplete), Request.MakeResponse(Status));
			}

			virtual void SetPriority(EPriority) override {}
			virtual void Cancel() override { ++Cache.NumCancels; Complete(EStatus::Canceled); }
			virtual void Wait() override { ++Cache.NumWaits; Complete(EStatus::Ok); }
		};

		TArray<TRefCountPtr<FPendingPut>> PendingPuts;
		int32 NumWaits = 0;
		int32 NumCancels = 0;

		virtual ~FDeferredMemoryCache() override
		{
			while (!PendingPuts.IsEmpty())
			{
				CompletePut(PendingPuts.Num() - 1, EStatus::Canceled);
			}
		}

		virtual void Put(TConstArrayView<FCachePutRequest> Requests, IRequestOwner& Owner,
			FOnCachePutComplete&& OnComplete) override
		{
			check(Requests.Num() == 1);
			++NumWrites;
			TRefCountPtr<FPendingPut> Put = new FPendingPut(*this, Owner, Requests[0], MoveTemp(OnComplete));
			Owner.Begin(Put.GetReference());
			PendingPuts.Add(MoveTemp(Put));
		}

		void CompletePut(int32 Index, EStatus Status = EStatus::Ok)
		{
			TRefCountPtr<FPendingPut> Put = MoveTemp(PendingPuts[Index]);
			PendingPuts.RemoveAt(Index);
			Put->Complete(Status);
		}
	};

	FCacheRecord ReplaceValue(const FCacheRecord& Record, const FValueId& Id, const FValue* Replacement)
	{
		FCacheRecordBuilder Builder(Record.GetKey());
		for (const FValueWithId& Value : Record.GetValues())
		{
			if (Value.GetId() != Id)
			{
				Builder.AddValue(Value);
			}
		}
		if (Replacement)
		{
			Builder.AddValue(Id, *Replacement);
		}
		return Builder.Build();
	}

	FGaussianSplatFormatQuantized MakeFormat(int32 SHDegree, bool bCoarseFirst = false)
	{
		FGaussianSplatFormatQuantized Format;
		Format.NumSplats = 59;
		Format.SHDegree = SHDegree;
		Format.ScaleScaleBias[0] = FVector3f(2.0f);
		Format.ColorScaleBias[1] = FVector4f(0.5f);
		const uint32 Counts[] = { 16, 16, 1, 16, 1, 9 };
		const uint32 Levels[] = { 0, 0, 0, 1, 1, 2 };
		const uint32 Parents[] = { 3, 3, 4, 5, 5, ~0u };
		const uint32 Order[] = { 5, 3, 4, 0, 1, 2 };
		uint32 NewIndices[6] = {};
		for (uint32 Index = 0; Index < 6; ++Index)
		{
			NewIndices[bCoarseFirst ? Order[Index] : Index] = Index;
		}
		uint32 SplatOffset = 0;
		for (uint32 Index = 0; Index < 6; ++Index)
		{
			const uint32 SourceIndex = bCoarseFirst ? Order[Index] : Index;
			FGaussianSplatCluster Cluster = {};
			Cluster.SplatOffset = SplatOffset;
			Cluster.SplatCount = Counts[SourceIndex];
			Cluster.Level = Levels[SourceIndex];
			Cluster.ParentIndex = Parents[SourceIndex] == ~0u ? ~0u : NewIndices[Parents[SourceIndex]];
			Cluster.Error = float(Cluster.Level);
			Format.Clusters.Add(Cluster);
			SplatOffset += Cluster.SplatCount;
		}
		Format.Data.SetNumUninitialized(FGaussianSplatFormatQuantized::CalculateDataElements(Format.NumSplats, GaussianSplatCommon::GetSHDimension(SHDegree)));
		for (int32 Index = 0; Index < Format.Data.Num(); ++Index)
		{
			Format.Data[Index] = uint32(Index) * 17u;
		}
		return Format;
	}

	TArray<uint8> SerializeFormat(FGaussianSplatFormatQuantized& Format)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		Format.DerivedDataWrite(Writer);
		return Bytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatChunkRoundTripTest, "GaussianSplat.DerivedData.ChunkRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatChunkRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::DerivedData;
	using namespace GaussianSplat::DerivedData::Tests;
	for (int32 SHDegree = 0; SHDegree <= 3; ++SHDegree)
	{
		for (bool bCoarseFirst : { false, true })
		{
			FGaussianSplatFormatQuantized Source = MakeFormat(SHDegree, bCoarseFirst);
			if (SHDegree == 0)
			{
				// Match the unused higher-order SH metadata produced by the existing quantizer.
				Source.SHScaleBias[0] = FVector3f(-std::numeric_limits<float>::infinity());
				Source.SHScaleBias[1] = FVector3f(TNumericLimits<float>::Max());
			}

			FMemoryCache Cache;
			const uint64 ChunkSize = 1600;
			FGaussianSplatFormatQuantized Result;
			TestFalse(TEXT("Missing record is a cache miss"), ReadCache(Cache, TEXT("Test"), TEXT("RoundTrip"), ChunkSize, Result));
			if (!TestTrue(TEXT("Write bounded chunks"), WriteCache(Cache, TEXT("Test"), TEXT("RoundTrip"), Source, ChunkSize)))
			{
				return false;
			}

			TestEqual(TEXT("Write uses one record request"), Cache.NumWrites, 1);
			for (const auto& Pair : Cache.Records)
			{
				for (const UE::DerivedData::FValueWithId& Value : Pair.Value.GetValues())
				{
					TestTrue(TEXT("Each cache value fits the budget"), Value.GetRawSize() <= ChunkSize);
				}
			}
			const int32 PreviousReads = Cache.NumReads;
			TestTrue(TEXT("Read all chunks"), ReadCache(Cache, TEXT("Test"), TEXT("RoundTrip"), ChunkSize, Result));
			TestEqual(TEXT("Complete asset uses one record request"), Cache.NumReads - PreviousReads, 1);
			TestTrue(TEXT("Complete format round trips without changing layout or metadata"), SerializeFormat(Source) == SerializeFormat(Result));
			if (SHDegree == 3)
			{
				FManifest Manifest;
				TestTrue(TEXT("Build manifest"), BuildManifest(Source, ChunkSize, Manifest));
				TestTrue(TEXT("One LOD spans multiple chunks"), Manifest.Chunks.Num() > Manifest.Levels.Num());
			}
		}
	}

	FMemoryCache EmptyCache;
	FGaussianSplatFormatQuantized Empty;
	FGaussianSplatFormatQuantized EmptyResult;
	TestTrue(TEXT("Cache empty format"), WriteCache(EmptyCache, TEXT("Empty"), TEXT("Empty"), Empty, 1600));
	TestTrue(TEXT("Read empty format"), ReadCache(EmptyCache, TEXT("Empty"), TEXT("Empty"), 1600, EmptyResult));
	TestEqual(TEXT("Empty format needs only a manifest"), EmptyCache.Records.CreateConstIterator().Value().GetValues().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatChunkFailureTest, "GaussianSplat.DerivedData.ChunkFailures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatChunkFailureTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::DerivedData;
	using namespace GaussianSplat::DerivedData::Tests;
	using namespace UE::DerivedData;
	FGaussianSplatFormatQuantized Source = MakeFormat(3);
	FMemoryCache Cache;
	if (!TestTrue(TEXT("Seed cache"), WriteCache(Cache, TEXT("Test"), TEXT("Failures"), Source, 1600)))
	{
		return false;
	}

	FGaussianSplatFormatQuantized Result = MakeFormat(0);
	const TArray<uint8> OriginalResult = SerializeFormat(Result);
	const FCacheRecord OriginalRecord = Cache.Records.CreateConstIterator().Value();
	const FCacheKey Key = OriginalRecord.GetKey();
	const FValueId ManifestValueId = FValueId::FromName(TEXT("Manifest"));
	const FValueId PayloadId = FValueId::FromName(TEXT("Chunk")).MakeIndexed(0);
	const FValue ManifestValue = OriginalRecord.GetValue(ManifestValueId);
	const FValue PayloadValue = OriginalRecord.GetValue(PayloadId);
	for (const FValueId& Id : { ManifestValueId, PayloadId })
	{
		Cache.Records.Add(Key, ReplaceValue(OriginalRecord, Id, nullptr));
		TestFalse(TEXT("Missing record value is a cache miss"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
		TestTrue(TEXT("Incomplete read preserves previous runtime data"), SerializeFormat(Result) == OriginalResult);
	}

	const FValue StrippedValue = PayloadValue.RemoveData();
	Cache.Records.Add(Key, ReplaceValue(OriginalRecord, PayloadId, &StrippedValue));
	TestFalse(TEXT("Chunk reference without data is a cache miss"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	Cache.Records.Add(Key, ReplaceValue(OriginalRecord, PayloadId, &ManifestValue));
	TestFalse(TEXT("Incorrect payload hash/size is rejected"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));

	const FValueId UnexpectedId = FValueId::FromName(TEXT("Unexpected"));
	Cache.Records.Add(Key, ReplaceValue(OriginalRecord, UnexpectedId, &PayloadValue));
	TestFalse(TEXT("Unexpected extra value is rejected"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	Cache.Records.Add(Key, ReplaceValue(ReplaceValue(OriginalRecord, PayloadId, nullptr), UnexpectedId, &PayloadValue));
	TestFalse(TEXT("Correct count with incorrect value ID is rejected"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));

	for (int32 ByteOffset : { 4, 8, 144 })
	{
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(int32(ManifestValue.GetRawSize()));
		TestTrue(TEXT("Read manifest bytes"), ManifestValue.GetData().TryDecompressTo(MakeMemoryView(Bytes)));
		// Invalid version, oversized splat count, and invalid descriptor count respectively.
		FMemory::Memset(Bytes.GetData() + ByteOffset, 0xff, sizeof(uint32));
		const FValue InvalidManifest = FValue::Compress(MakeSharedBufferFromArray(MoveTemp(Bytes)));
		Cache.Records.Add(Key, ReplaceValue(OriginalRecord, ManifestValueId, &InvalidManifest));
		TestFalse(TEXT("Invalid manifest is rejected"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	}
	TestTrue(TEXT("Rejected records preserve previous runtime data"), SerializeFormat(Result) == OriginalResult);

	Cache.bFailReads = true;
	Cache.Records.Add(Key, OriginalRecord);
	TestFalse(TEXT("Error response is rejected even with record data"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	TestTrue(TEXT("Error response preserves previous runtime data"), SerializeFormat(Result) == OriginalResult);
	Cache.bFailReads = false;
	TestTrue(TEXT("Rebuild repairs the record"), WriteCache(Cache, TEXT("Test"), TEXT("Failures"), Source, 1600));
	TestTrue(TEXT("Repaired cache can be loaded"), ReadCache(Cache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	TestTrue(TEXT("Repaired cache matches source"), SerializeFormat(Result) == SerializeFormat(Source));

	FMemoryCache FailedCache;
	FailedCache.bFailWrites = true;
	AddExpectedError(TEXT("Record write failed."), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("Write submission does not report cache completion"), WriteCache(FailedCache, TEXT("Test"), TEXT("Failures"), Source, 1600));
	TestFalse(TEXT("Failed record write remains a cache miss"), ReadCache(FailedCache, TEXT("Test"), TEXT("Failures"), 1600, Result));
	FailedCache.bFailWrites = false;
	TestFalse(TEXT("A cluster that cannot fit is rejected"), WriteCache(FailedCache, TEXT("Test"), TEXT("Failures"), Source, 128));
	TestTrue(TEXT("Invalid chunk budget writes nothing"), FailedCache.Records.IsEmpty());
	FManifest Manifest;
	TestFalse(TEXT("Zero chunk budget is rejected"), BuildManifest(Source, 0, Manifest));
	Source.SHDegree = 4;
	TestFalse(TEXT("Invalid degree is rejected before calculating stride"), BuildManifest(Source, 1600, Manifest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatChunkBoundaryTest, "GaussianSplat.DerivedData.ChunkBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatChunkBoundaryTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::DerivedData;
	using namespace GaussianSplat::DerivedData::Tests;
	FGaussianSplatFormatQuantized Source = MakeFormat(3);
	const uint64 ClusterSize = sizeof(FGaussianSplatCluster) + uint64(Source.Clusters[0].SplatCount) * 80;
	FManifest Manifest;
	TestTrue(TEXT("Exact cluster budget succeeds"), BuildManifest(Source, ClusterSize, Manifest));
	TestEqual(TEXT("Exact budget includes one full cluster"), Manifest.Chunks[0].Range.ClusterCount, 1u);
	TestFalse(TEXT("One byte below a full cluster is rejected"), BuildManifest(Source, ClusterSize - 1, Manifest));
	TestTrue(TEXT("Larger budget permits multiple clusters per chunk"), BuildManifest(Source, 1600, Manifest));
	TestEqual(TEXT("Chunk can span adjacent LODs"), Manifest.Chunks[2].Range.ClusterCount, 2u);
	TestTrue(TEXT("One chunk can contain the complete hierarchy"), BuildManifest(Source, DefaultChunkSizeInBytes, Manifest));
	TestEqual(TEXT("Small hierarchy uses one chunk"), Manifest.Chunks.Num(), 1);
	Source.Clusters[1].SplatOffset++;
	TestFalse(TEXT("Invalid source hierarchy is not cached"), BuildManifest(Source, 1600, Manifest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatAsyncRecordWriteTest, "GaussianSplat.DerivedData.AsyncRecordWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatAsyncRecordWriteTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::DerivedData;
	using namespace GaussianSplat::DerivedData::Tests;
	using namespace UE::DerivedData;

	FDeferredMemoryCache Cache;
	TArray<uint8> Expected;
	int32 NumChunks = 0;
	{
		FGaussianSplatFormatQuantized Source = MakeFormat(3);
		Expected = SerializeFormat(Source);
		FManifest Manifest;
		TestTrue(TEXT("Build expected manifest"), BuildManifest(Source, 1600, Manifest));
		NumChunks = Manifest.Chunks.Num();
		TestTrue(TEXT("Submit record before completion"), WriteCache(Cache, TEXT("Async"), TEXT("Async"), Source, 1600));
	}

	TestEqual(TEXT("Write does not wait on the caller"), Cache.NumWaits, 0);
	TestEqual(TEXT("Request survives local request owner"), Cache.NumCancels, 0);
	if (!TestEqual(TEXT("All chunks and manifest use one pending request"), Cache.PendingPuts.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Pending record owns every value"), Cache.PendingPuts[0]->Request.Record.GetValues().Num(), NumChunks + 1);
	FGaussianSplatFormatQuantized Result;
	TestFalse(TEXT("Pending record is unavailable"), ReadCache(Cache, TEXT("Async"), TEXT("Async"), 1600, Result));
	// Complete after the source arrays and temporary name/key have been destroyed.
	Cache.CompletePut(0);
	TestEqual(TEXT("Completion submits no further requests"), Cache.NumWrites, 1);
	TestTrue(TEXT("Completed record is readable"), ReadCache(Cache, TEXT("Async"), TEXT("Async"), 1600, Result));
	TestTrue(TEXT("Deferred record owns its compressed payloads"), SerializeFormat(Result) == Expected);

	for (EStatus Failure : { EStatus::Error, EStatus::Canceled })
	{
		FDeferredMemoryCache FailedCache;
		TestTrue(TEXT("Submit failing record"), WriteCache(FailedCache, TEXT("Failure"), TEXT("Failure"), MakeFormat(3), 1600));
		if (Failure == EStatus::Error)
		{
			AddExpectedError(TEXT("Record write failed."), EAutomationExpectedErrorFlags::Contains, 1);
		}
		FailedCache.CompletePut(0, Failure);
		TestTrue(TEXT("Failure leaves no pending requests"), FailedCache.PendingPuts.IsEmpty());
		TestFalse(TEXT("Failed record is not readable"), ReadCache(FailedCache, TEXT("Failure"), TEXT("Failure"), 1600, Result));
	}

	FDeferredMemoryCache EmptyCache;
	TestTrue(TEXT("Empty format submits a record"), WriteCache(EmptyCache, TEXT("Empty"), TEXT("Empty"), {}, 1600));
	TestEqual(TEXT("Empty format has one pending record"), EmptyCache.PendingPuts.Num(), 1);
	EmptyCache.CompletePut(0);
	TestTrue(TEXT("Empty format round trips asynchronously"), ReadCache(EmptyCache, TEXT("Empty"), TEXT("Empty"), 1600, Result));
	return true;
}

#endif
