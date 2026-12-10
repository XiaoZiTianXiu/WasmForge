// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/AssetDataEnvelope.h"

#include "Containers/Array.h"
#include "LogProvenanceC2PA.h"
#include "Serialization/Archive.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/ObjectVersion.h"

namespace UE::ProvenanceC2PA
{
FAssetDataEnvelope FAssetDataEnvelope::ForThisBuild()
{
	FAssetDataEnvelope Envelope;
	Envelope.FileVersionUE4 = GPackageFileUEVersion.FileVersionUE4;
	Envelope.FileVersionUE5 = GPackageFileUEVersion.FileVersionUE5;
	Envelope.CustomVersions = FCurrentCustomVersions::GetAll();
	return Envelope;
}

int64 FAssetDataEnvelope::GetSerializedSize() const
{
	TArray<uint8> Measured;
	FMemoryWriter Writer(Measured);

	// Copied because serializing is one call for both directions and the writing half changes nothing. Measuring is not
	// the caller's business to have to work around.
	FAssetDataEnvelope Envelope = *this;
	Envelope.Serialize(Writer);

	return static_cast<int64>(Measured.Num());
}

bool FAssetDataEnvelope::Serialize(FArchive& InOutArchive)
{
	uint32 SerializedMagic = Magic;
	InOutArchive << SerializedMagic;
	if (InOutArchive.IsLoading() && SerializedMagic != Magic)
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "These are not C2PA provenance bytes, so nothing was read from them.");
		return false;
	}

	InOutArchive << Version;
	if (InOutArchive.IsLoading() && Version > static_cast<uint8>(EVersion::Latest))
	{
		// Refused rather than attempted: a newer envelope may put the versions somewhere else, and reading the payload
		// without them is how bytes come back as something they never were.
		UE_LOGF(LogProvenanceC2PA, Warning,
			"This provenance data was written by a newer build (envelope version %u) and cannot be read here.", Version
			);
		return false;
	}

	InOutArchive << FileVersionUE4;
	InOutArchive << FileVersionUE5;

	InOutArchive << CustomVersionFormat;
	CustomVersions.Serialize(InOutArchive, static_cast<ECustomVersionSerializationFormat>(CustomVersionFormat));

	return true;
}

void FAssetDataEnvelope::ApplyTo(FArchive& InOutArchive) const
{
	InOutArchive.SetUEVer(FPackageFileVersion(FileVersionUE4, static_cast<EUnrealEngineObjectUE5Version>(FileVersionUE5)));
	InOutArchive.SetCustomVersions(CustomVersions);
}
}
