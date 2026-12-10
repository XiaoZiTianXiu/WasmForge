// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/AssetDataSerializationUtils.h"

#include "Provenance/Data/AssetDataC2PA.h"
#include "Provenance/Data/AssetDataEnvelope.h"
#include "Serialization/Archive.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Class.h"

namespace UE::ProvenanceC2PA::AssetDataSerializationUtils
{
void SaveAssetData(FArchive& OutArchive, FAssetDataC2PA& InAssetData)
{
	FAssetDataEnvelope Envelope = FAssetDataEnvelope::ForThisBuild();
	Envelope.Serialize(OutArchive);

	// Wrapped only after the envelope, so that everything before it is plain bytes a reader can get at before it knows how
	// to read the rest. @see AssetDataSerializationUtils::SaveAssetData for why the wrapper is not the caller's to supply.
	FObjectAndNameAsStringProxyArchive ProxyArchive(OutArchive, /*bInLoadIfFindFails*/ false);
	FAssetDataC2PA::StaticStruct()->SerializeItem(ProxyArchive, &InAssetData, /*Defaults*/ nullptr);
}

bool LoadAssetData(FArchive& InArchive, FAssetDataC2PA& OutAssetData)
{
	FAssetDataEnvelope Envelope;
	if (!Envelope.Serialize(InArchive))
	{
		return false;
	}

	// On the archive itself, and before the proxy exists. @see FAssetDataEnvelope::ApplyTo for why the order matters.
	Envelope.ApplyTo(InArchive);

	FObjectAndNameAsStringProxyArchive ProxyArchive(InArchive, /*bInLoadIfFindFails*/ true);
	FAssetDataC2PA::StaticStruct()->SerializeItem(ProxyArchive, &OutAssetData, /*Defaults*/ nullptr);
	return !ProxyArchive.IsError() && !InArchive.IsError();
}

int64 GetEnvelopeSize()
{
	return FAssetDataEnvelope::ForThisBuild().GetSerializedSize();
}
}
