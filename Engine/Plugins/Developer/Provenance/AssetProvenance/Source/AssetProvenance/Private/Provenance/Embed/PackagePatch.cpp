// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Embed/PackagePatch.h"

#include "AssetRegistry/PackageReader.h"
#include "HAL/UnrealMemory.h"
#include "IO/IoHash.h"
#include "LogAssetProvenance.h"
#include "Serialization/MemoryReader.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectResource.h"
#include "UObject/PackageFileSummary.h"

namespace UE::AssetProvenance::PackagePatchDetail
{
/** @return Where InMarker starts in InBytes, or INDEX_NONE. Reports a second occurrence, which would make the find ambiguous. */
static int64 FindUniqueMarker(const TArray<uint8>& InBytes, const TArray<uint8>& InMarker)
{
	if (InMarker.IsEmpty() || InBytes.Num() < InMarker.Num())
	{
		return INDEX_NONE;
	}

	int64 FoundAt = INDEX_NONE;
	const int64 LastStart = InBytes.Num() - InMarker.Num();
	for (int64 Start = 0; Start <= LastStart; ++Start)
	{
		if (FMemory::Memcmp(InBytes.GetData() + Start, InMarker.GetData(), InMarker.Num()) != 0)
		{
			continue;
		}

		if (FoundAt != INDEX_NONE)
		{
			UE_LOGF(LogAssetProvenance, Warning, "The payload marker appears at both %" INT64_FMT " and %" INT64_FMT ", so which one is the provenance data cannot be told apart.",
				FoundAt, Start
				);
			return INDEX_NONE;
		}

		FoundAt = Start;
	}

	return FoundAt;
}

/**
 * Reads the summary of a saved package.
 *
 * @return Whether OutSummary was filled in. A short or unreadable file is reported rather than trusted.
 */
static bool ReadSummary(const TArray<uint8>& InPackageBytes, FPackageFileSummary& OutSummary)
{
	FMemoryReader Reader(InPackageBytes, /*bIsPersistent*/ true);
	Reader << OutSummary;
	if (Reader.IsError())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The saved package's summary could not be read.");
		return false;
	}

	return true;
}

/**
 * Logs which export holds the payload, to compare against the marker search that actually located it.
 *
 * Read through FPackageReader rather than by hand: an export's ObjectName is an index into the package's name map, so
 * serializing FObjectExport through any archive that cannot resolve names reads the index as a string and every field
 * after it lands on the wrong bytes.
 *
 * Whether the asset user data lands in one contiguous export is an open question, and this is what answers it. Nothing
 * else depends on the answer.
 */
static void LogExportCovering(const TArray<uint8>& InPackageBytes, int64 InPayloadOffset, int64 InPayloadSize)
{
	FPackageReader Reader;
	FPackageReader::EOpenPackageResult OpenResult = FPackageReader::EOpenPackageResult::Success;
	// FMemoryReader only refers to the array, which outlives this call, and the package reader takes the loader over.
	if (!Reader.OpenPackageFile(MakeUnique<FMemoryReader>(InPackageBytes, /*bIsPersistent*/ true), &OpenResult))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The saved package could not be opened to find the export holding the provenance data: %ls.",
			LexToString(OpenResult)
			);
		return;
	}

	TArray<FObjectExport> Exports;
	if (!Reader.GetExports(Exports))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The saved package's export map could not be read.");
		return;
	}

	const int64 PayloadEnd = InPayloadOffset + InPayloadSize;
	for (int32 Index = 0; Index < Exports.Num(); ++Index)
	{
		const FObjectExport& Export = Exports[Index];
		const int64 ExportEnd = Export.SerialOffset + Export.SerialSize;
		if (Export.SerialOffset > InPayloadOffset || InPayloadOffset >= ExportEnd)
		{
			continue;
		}

		// Whether the payload fits inside the one export is the point: a payload spilling across two of them would mean
		// the export map cannot describe the region that has to be excluded.
		UE_LOGF(LogAssetProvenance, Display, "The provenance data sits in export %d of %d, '%ls', spanning %" INT64_FMT " for %" INT64_FMT " bytes. The payload is %ls that export.",
			Index, Exports.Num(), *Export.ObjectName.ToString(), Export.SerialOffset, Export.SerialSize,
			PayloadEnd <= ExportEnd ? TEXT("wholly inside") : TEXT("NOT WHOLLY INSIDE")
			);
		return;
	}

	UE_LOGF(LogAssetProvenance, Warning, "None of the %d exports covers the provenance data at %" INT64_FMT ".", Exports.Num(), InPayloadOffset);
}
}

namespace UE::AssetProvenance
{
bool FindPackageRegions(const TArray<uint8>& InPackageBytes, const TArray<uint8>& InMarker, int64 InPayloadSize, FPackageRegions& OutRegions)
{
	FPackageFileSummary Summary;
	if (!PackagePatchDetail::ReadSummary(InPackageBytes, Summary))
	{
		return false;
	}

	FPackageRegions Regions;
	Regions.PayloadOffset = PackagePatchDetail::FindUniqueMarker(InPackageBytes, InMarker);
	Regions.PayloadSize = InPayloadSize;
	if (Regions.PayloadOffset == INDEX_NONE)
	{
		UE_LOGF(LogAssetProvenance, Warning, "The reserved payload could not be found in the saved package.");
		return false;
	}

	if (Regions.PayloadOffset + Regions.PayloadSize > InPackageBytes.Num())
	{
		UE_LOGF(LogAssetProvenance, Warning, "The reserved payload runs past the end of the saved package.");
		return false;
	}

	Regions.SavedHashOffset = Summary.GetSavedHashRelativeOffset();
	if (Regions.SavedHashOffset < 0 || Regions.SavedHashOffset + sizeof(FIoHash) > static_cast<uint64>(InPackageBytes.Num()))
	{
		UE_LOGF(LogAssetProvenance, Warning, "The saved package reports its hash at %" INT64_FMT ", which is not inside it.", Regions.SavedHashOffset);
		return false;
	}

	// The engine stops hashing at the payload table of contents, because the package trailer after it may be stored
	// elsewhere entirely. Matching that is what makes the recomputed hash agree with what a reader would derive.
	Regions.SavedHashEnd = Summary.PayloadTocOffset > 0 ? Summary.PayloadTocOffset : InPackageBytes.Num();

	UE_LOGF(LogAssetProvenance, Display, "The saved package is %d bytes: payload at %" INT64_FMT " for %" INT64_FMT ", engine hash at %" INT64_FMT " covering %" INT64_FMT ".",
		InPackageBytes.Num(), Regions.PayloadOffset, Regions.PayloadSize, Regions.SavedHashOffset, Regions.SavedHashEnd
		);
	PackagePatchDetail::LogExportCovering(InPackageBytes, Regions.PayloadOffset, Regions.PayloadSize);

	OutRegions = Regions;
	return true;
}

bool PatchPackage(TArray<uint8>& InOutPackageBytes, const FPackageRegions& InRegions, TConstArrayView<uint8> InPayload)
{
	if (!InRegions.IsValid())
	{
		return false;
	}

	if (InPayload.Num() > InRegions.PayloadSize)
	{
		UE_LOGF(LogAssetProvenance, Warning, 
			"The provenance data is %d bytes where %" INT64_FMT " were reserved, so patching it in would move everything after it.",
			InPayload.Num(), InRegions.PayloadSize
			);
		return false;
	}

	uint8* const PayloadRegion = InOutPackageBytes.GetData() + InRegions.PayloadOffset;
	FMemory::Memcpy(PayloadRegion, InPayload.GetData(), InPayload.Num());
	// The rest of the region is zeroed rather than left as it was, so the same payload always produces the same package
	// bytes no matter what an earlier reservation or patch put there.
	FMemory::Memzero(PayloadRegion + InPayload.Num(), InRegions.PayloadSize - InPayload.Num());

	// Zeroed before hashing, because the engine hashes the buffer while this field still holds its serialized default and
	// only then writes the result into it. Hashing over the engine's own value instead would produce a number no reader
	// could reproduce.
	FMemory::Memzero(InOutPackageBytes.GetData() + InRegions.SavedHashOffset, sizeof(FIoHash));

	const FIoHash SavedHash = FIoHash::HashBuffer(InOutPackageBytes.GetData(), InRegions.SavedHashEnd);
	FMemory::Memcpy(InOutPackageBytes.GetData() + InRegions.SavedHashOffset, &SavedHash, sizeof(FIoHash));

	return true;
}
}
