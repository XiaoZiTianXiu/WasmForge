// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "DerivedDataCache.h"
#include "DerivedDataCachePolicy.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValue.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "MaterialDomain.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "Serialization/CompactBinary.h"
#include "Serialization/MemoryReader.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshDescription.h"
#include "StaticMeshDescriptionCache.h"
#include "StaticMeshOperations.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Verifies the content-addressed cache record for static mesh source mesh descriptions:
 * identity stability/sensitivity, record production, and that the cached payload value round-trips
 * to the committed mesh description (deserialized with versions sourced from the live asset, since
 * record metadata cannot be relied upon to read back). Also confirms the producer attaches the
 * informational metadata, which consumers must never depend on reading back from the cache.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStaticMeshDescriptionCacheRecordTest, "Editor.Meshes.StaticMesh.MeshDescriptionCacheRecord", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace UE::Private::StaticMeshDescriptionCacheTest
{

UStaticMesh* CreateTestStaticMesh()
{
	const FName MaterialSlotName(TEXT("TestMaterialSlot"));

	UStaticMesh* StaticMesh = NewObject<UStaticMesh>(GetTransientPackage(), NAME_None, RF_Transient);
	StaticMesh->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface), MaterialSlotName, MaterialSlotName));

	StaticMesh->SetNumSourceModels(1);
	UStaticMeshDescription* StaticMeshDescription = UStaticMesh::CreateStaticMeshDescription();
	const FPolygonGroupID PolygonGroupID = StaticMeshDescription->CreatePolygonGroup();
	StaticMeshDescription->SetPolygonGroupMaterialSlotName(PolygonGroupID, MaterialSlotName);
	FPolygonID PolygonIDs[6];
	StaticMeshDescription->CreateCube(FVector::ZeroVector, FVector(50.0), PolygonGroupID,
		PolygonIDs[0], PolygonIDs[1], PolygonIDs[2], PolygonIDs[3], PolygonIDs[4], PolygonIDs[5]);

	FMeshDescription* MeshDescription = StaticMesh->CreateMeshDescription(0);
	*MeshDescription = StaticMeshDescription->GetMeshDescription();

	return StaticMesh;
}

void CommitWithHashAsGuid(UStaticMesh* StaticMesh)
{
	UStaticMesh::FCommitMeshDescriptionParams Params;
	Params.bUseHashAsGuid = true;
	Params.bMarkPackageDirty = false;
	StaticMesh->CommitMeshDescription(0, Params);
}

} // namespace UE::Private::StaticMeshDescriptionCacheTest

bool FStaticMeshDescriptionCacheRecordTest::RunTest(const FString& Parameters)
{
	using namespace UE::DerivedData;
	using namespace UE::Private::StaticMeshDescriptionCacheTest;

	UStaticMesh* StaticMesh = CreateTestStaticMesh();
	CommitWithHashAsGuid(StaticMesh);

	FStaticMeshSourceModel& SourceModel = StaticMesh->GetSourceModel(0);
	FMeshDescriptionBulkData* BulkData = SourceModel.GetMeshDescriptionBulkData();
	UTEST_NOT_NULL(TEXT("Mesh description bulk data"), BulkData);

	// Identity: valid, stable across identical recommits, sensitive to content changes.
	const FMeshDescriptionCacheId CacheId = BulkData->GetUnversionedCacheId();
	UTEST_TRUE(TEXT("Cache id is valid after commit"), CacheId.IsValid());

	CommitWithHashAsGuid(StaticMesh);
	UTEST_TRUE(TEXT("Cache id is stable across identical recommits"), BulkData->GetUnversionedCacheId() == CacheId);

	{
		FMeshDescription* MeshDescription = StaticMesh->GetMeshDescription(0);
		UTEST_NOT_NULL(TEXT("Cached mesh description"), MeshDescription);
		TVertexAttributesRef<FVector3f> VertexPositions = FStaticMeshAttributes(*MeshDescription).GetVertexPositions();
		VertexPositions[FVertexID(0)] += FVector3f(1.0f, 0.0f, 0.0f);
		CommitWithHashAsGuid(StaticMesh);
	}
	const FMeshDescriptionCacheId MutatedCacheId = BulkData->GetUnversionedCacheId();
	UTEST_TRUE(TEXT("Cache id changes when the content changes"), MutatedCacheId != CacheId);

	// Produce the record deterministically.
	const UE::FSharedString Name(StaticMesh->GetPathName());
	{
		FRequestOwner BlockingOwner(EPriority::Blocking);
		UE::StaticMesh::PutMeshDescriptionCacheRecord(BlockingOwner, Name, SourceModel);
		BlockingOwner.Wait();
	}

	// Fetch the record back directly from the cache.
	const FCacheKey CacheKey = UE::StaticMesh::MakeMeshDescriptionCacheKey(MutatedCacheId);
	FValue PayloadValue;
	FCbObject RecordMeta;
	bool bFetched = false;
	{
		FCacheGetRequest Request;
		Request.Name = Name;
		Request.Key = CacheKey;
		Request.Policy = FCacheRecordPolicy(ECachePolicy::Default);

		FRequestOwner BlockingOwner(EPriority::Blocking);
		GetCache().Get(MakeArrayView(&Request, 1), BlockingOwner,
			[&bFetched, &PayloadValue, &RecordMeta](FCacheGetResponse&& Response)
			{
				if (Response.Status == EStatus::Ok)
				{
					bFetched = true;
					PayloadValue = Response.Record.GetValue(UE::StaticMesh::GetMeshDescriptionValueId());
					RecordMeta = Response.Record.GetMeta();
				}
			});
		BlockingOwner.Wait();
	}
	UTEST_TRUE(TEXT("Cache record exists after production"), bFetched);
	UTEST_TRUE(TEXT("Payload value has data"), PayloadValue.HasData());

	// The record's single value (the payload) must be byte-identical to the committed bulk data payload.
	FMeshDescriptionCachePayload CachePayload;
	UTEST_TRUE(TEXT("Bulk data payload is accessible"), BulkData->TryGetCachePayload(CachePayload));
	UTEST_TRUE(TEXT("Record payload hash matches the committed payload"), PayloadValue.GetRawHash() == CachePayload.Payload.GetRawHash());

	// Round-trip: deserialize the cached payload value. The archive versions come from the live
	// source (CachePayload), never from the record metadata — record metadata cannot be relied
	// upon to read back through a build pipeline, so a consumer sources versioning from the asset.
	const FSharedBuffer PayloadBuffer = PayloadValue.GetData().Decompress();
	FMemoryReaderView Reader(PayloadBuffer.GetView(), /*bIsPersistent=*/ true);
	Reader.SetUEVer(CachePayload.UEVersion);
	Reader.SetLicenseeUEVer(CachePayload.LicenseeUEVersion);
	Reader.SetCustomVersions(CachePayload.CustomVersions);

	FMeshDescription RoundTrippedMeshDescription;
	Reader << RoundTrippedMeshDescription;
	UTEST_FALSE(TEXT("Round-tripped mesh description is not empty"), RoundTrippedMeshDescription.IsEmpty());

	const FMeshDescription* SourceMeshDescription = StaticMesh->GetMeshDescription(0);
	UTEST_NOT_NULL(TEXT("Source mesh description"), SourceMeshDescription);
	UTEST_EQUAL(TEXT("Triangle count round-trips"), RoundTrippedMeshDescription.Triangles().Num(), SourceMeshDescription->Triangles().Num());
	UTEST_EQUAL(TEXT("Vertex count round-trips"), RoundTrippedMeshDescription.Vertices().Num(), SourceMeshDescription->Vertices().Num());

	TVertexAttributesConstRef<FVector3f> SourcePositions = FStaticMeshConstAttributes(*SourceMeshDescription).GetVertexPositions();
	TVertexAttributesConstRef<FVector3f> RoundTrippedPositions = FStaticMeshConstAttributes(RoundTrippedMeshDescription).GetVertexPositions();
	for (const FVertexID VertexID : SourceMeshDescription->Vertices().GetElementIDs())
	{
		if (!SourcePositions[VertexID].Equals(RoundTrippedPositions[VertexID]))
		{
			AddError(FString::Printf(TEXT("Vertex %d position does not round-trip"), VertexID.GetValue()));
			return false;
		}
	}

	// The producer attaches informational metadata (schema + best-effort counts) as record
	// metadata. Verified here for producer correctness only; consumers must not depend on reading
	// it back from the cache.
	UTEST_EQUAL(TEXT("Record metadata schema version"), RecordMeta["MetaDataSchema"].AsInt32(), 1);
	if (SourceModel.CacheMeshDescriptionTrianglesCount != MAX_uint32)
	{
		UTEST_EQUAL(TEXT("Record metadata triangle count matches the asset-side cache"), RecordMeta["Triangles"].AsUInt32(), SourceModel.CacheMeshDescriptionTrianglesCount);
		UTEST_EQUAL(TEXT("Record metadata vertex count matches the asset-side cache"), RecordMeta["Vertices"].AsUInt32(), SourceModel.CacheMeshDescriptionVerticesCount);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
