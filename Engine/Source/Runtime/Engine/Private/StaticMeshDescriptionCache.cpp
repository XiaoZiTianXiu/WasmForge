// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StaticMeshDescriptionCache.h"

#if WITH_EDITOR

#include "DerivedDataCache.h"
#include "DerivedDataCacheKeyBuilder.h"
#include "DerivedDataCachePolicy.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValue.h"
#include "Engine/StaticMeshSourceData.h"
#include "HAL/IConsoleManager.h"
#include "Math/BoxSphereBounds.h"
#include "MeshDescription.h"
#include "Serialization/CompactBinaryWriter.h"

static TAutoConsoleVariable<bool> CVarPutStaticMeshDescriptionInDDC(
	TEXT("r.StaticMesh.PutMeshDescriptionInDDC"),
	true,
	TEXT("Store committed static mesh source mesh descriptions as content-addressed records in the derived data cache."),
	ECVF_Default);

namespace UE::StaticMesh
{

DerivedData::FCacheKey MakeMeshDescriptionCacheKey(const FMeshDescriptionCacheId& CacheId)
{
	// Bump to orphan all existing records when the record layout changes.
	static const FGuid SchemaVersion(TEXT("D3F50A71-6C28-4E9B-8A14-2B7C9E0F5A6D"));

	DerivedData::FCacheKeyBuilder KeyBuilder;
	KeyBuilder << SchemaVersion;
	KeyBuilder << CacheId.Hash;

	static const DerivedData::FCacheBucket Bucket(ANSITEXTVIEW("StaticMeshDescription"));
	return KeyBuilder.Build(Bucket);
}

const DerivedData::FValueId& GetMeshDescriptionValueId()
{
	static const DerivedData::FValueId Id = DerivedData::FValueId::FromName(ANSITEXTVIEW("MeshDescription"));
	return Id;
}

void PutMeshDescriptionCacheRecord(
	DerivedData::IRequestOwner& Owner,
	const FSharedString& Name,
	const FStaticMeshSourceModel& SourceModel)
{
	using namespace UE::DerivedData;

	if (!CVarPutStaticMeshDescriptionInDDC.GetValueOnAnyThread())
	{
		return;
	}

	const FMeshDescriptionBulkData* BulkData = SourceModel.GetMeshDescriptionBulkData();
	if (BulkData == nullptr || BulkData->IsEmpty())
	{
		// Generated LODs have no committed mesh description and therefore no record.
		return;
	}

	const FMeshDescriptionCacheId CacheId = BulkData->GetUnversionedCacheId();
	if (!CacheId.IsValid())
	{
		return;
	}
	const FCacheKey CacheKey = MakeMeshDescriptionCacheKey(CacheId);

	// Assemble the record up front on the calling thread: the probe completion callback below
	// must not touch the source model (it runs on a cache thread with no asset lifetime
	// guarantees). At both call sites the payload is resident or local — just committed, or
	// just loaded by the build — so this costs no network I/O.
	FMeshDescriptionCachePayload CachePayload;
	if (!BulkData->TryGetCachePayload(CachePayload))
	{
		return;
	}

	// All metadata about the payload — the archive versioning captured at commit time plus
	// best-effort descriptive info (triangle/vertex counts, bounds) — is attached as record
	// metadata, never as a value. Record metadata cannot be relied upon to survive a round trip
	// through a build pipeline and is excluded from content addressing and determinism checks, so
	// it is purely informational: nothing is required to read it back to consume the record. The
	// intended consumers chain off the content identity (the cache key), not the payload bytes,
	// and obtain any versioning they need from the live source rather than from this record.
	// Storing the raw payload as the single value keeps the record content-addressable and
	// reproducible regardless of what transient state happens to be resident at put time.
	FCbWriter MetaWriter;
	MetaWriter.BeginObject();
	MetaWriter.AddInteger(ANSITEXTVIEW("MetaDataSchema"), 1);
	MetaWriter.AddInteger(ANSITEXTVIEW("FileVersionUE4"), CachePayload.UEVersion.FileVersionUE4);
	MetaWriter.AddInteger(ANSITEXTVIEW("FileVersionUE5"), CachePayload.UEVersion.FileVersionUE5);
	MetaWriter.AddInteger(ANSITEXTVIEW("LicenseeUEVersion"), CachePayload.LicenseeUEVersion);
	MetaWriter.BeginArray(ANSITEXTVIEW("CustomVersions"));
	for (const FCustomVersion& CustomVersion : CachePayload.CustomVersions.GetAllVersions())
	{
		MetaWriter.BeginObject();
		MetaWriter.AddUuid(ANSITEXTVIEW("Key"), CustomVersion.Key);
		MetaWriter.AddInteger(ANSITEXTVIEW("Version"), CustomVersion.Version);
		MetaWriter.EndObject();
	}
	MetaWriter.EndArray();
	if (SourceModel.CacheMeshDescriptionTrianglesCount != MAX_uint32 && SourceModel.CacheMeshDescriptionVerticesCount != MAX_uint32)
	{
		MetaWriter.AddInteger(ANSITEXTVIEW("Triangles"), SourceModel.CacheMeshDescriptionTrianglesCount);
		MetaWriter.AddInteger(ANSITEXTVIEW("Vertices"), SourceModel.CacheMeshDescriptionVerticesCount);
	}
	if (const FMeshDescription* CachedMeshDescription = SourceModel.GetCachedMeshDescription())
	{
		const FBoxSphereBounds Bounds = CachedMeshDescription->GetBounds();
		MetaWriter.BeginArray(ANSITEXTVIEW("Bounds"));
		MetaWriter.AddFloat(Bounds.Origin.X);
		MetaWriter.AddFloat(Bounds.Origin.Y);
		MetaWriter.AddFloat(Bounds.Origin.Z);
		MetaWriter.AddFloat(Bounds.BoxExtent.X);
		MetaWriter.AddFloat(Bounds.BoxExtent.Y);
		MetaWriter.AddFloat(Bounds.BoxExtent.Z);
		MetaWriter.AddFloat(Bounds.SphereRadius);
		MetaWriter.EndArray();
	}
	MetaWriter.EndObject();

	FCacheRecordBuilder RecordBuilder(CacheKey);
	RecordBuilder.AddValue(GetMeshDescriptionValueId(), FValue(MoveTemp(CachePayload.Payload)));
	RecordBuilder.SetMeta(MetaWriter.Save().AsObject());

	// Probe for an existing record anywhere in the cache hierarchy (Query: no fetch, no
	// propagation) and chain the put from the completion callback on a miss, so the payload
	// upload is skipped whenever the record already exists and nothing here ever blocks on the
	// cache. The callback runs inside the owner's request barrier (IRequestOwner::End), which
	// makes issuing the chained put on the same owner safe, and the owner stays alive while it
	// has active requests, so capturing it by reference is safe for fire-and-forget callers.
	FCacheGetRequest ProbeRequest;
	ProbeRequest.Name = Name;
	ProbeRequest.Key = CacheKey;
	ProbeRequest.Policy = FCacheRecordPolicy(ECachePolicy::Query | ECachePolicy::SkipData);

	GetCache().Get(MakeArrayView(&ProbeRequest, 1), Owner,
		[&Owner, Record = RecordBuilder.Build()](FCacheGetResponse&& Response)
		{
			if (Response.Status != EStatus::Ok)
			{
				const FCachePutRequest PutRequest{ Response.Name, Record };
				GetCache().Put(MakeArrayView(&PutRequest, 1), Owner);
			}
		});
}

} // namespace UE::StaticMesh

#endif // WITH_EDITOR
