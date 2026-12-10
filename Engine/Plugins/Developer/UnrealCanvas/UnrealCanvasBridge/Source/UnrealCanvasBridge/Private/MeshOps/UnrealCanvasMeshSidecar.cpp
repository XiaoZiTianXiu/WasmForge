// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshOps/UnrealCanvasMeshSidecar.h"

#include "DynamicMesh/DynamicMesh3.h"
#include "HAL/FileManager.h"
#include "Hash/xxhash.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Memory/MemoryView.h"

namespace UE::UnrealCanvasBridge::MeshOps
{
namespace
{
	constexpr ANSICHAR Magic[8] = { 'M', 'R', 'L', 'N', 'D', 'M', 'S', 'H' };
	// 2: the payload's size and hash in the header. Version 1 files are refused
	// (the op starts from the GLB) and pruned with the rest of the unused store.
	constexpr uint32 FormatVersion = 2;
	// Magic, version, payload size, payload hash.
	constexpr int64 HeaderSize = sizeof(Magic) + sizeof(uint32) + sizeof(int64) + sizeof(uint64);
	constexpr double UnusedDaysBeforePrune = 30.0;
	const TCHAR* TempSuffix = TEXT(".tmp");

	FString StoreDir()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasMeshOps"), TEXT("Sidecars")));
	}
}

bool WriteMeshSidecar(const FString& Path, const UE::Geometry::FDynamicMesh3& Mesh, int32 MaterialCount, FString& OutError)
{
	// Serialize the body first: it registers the custom versions it uses, which
	// the header then records.
	TArray64<uint8> Body;
	FMemoryWriter64 BodyAr(Body, /*bIsPersistent*/ true);
	const_cast<UE::Geometry::FDynamicMesh3&>(Mesh).Serialize(BodyAr);
	FCustomVersionContainer Versions = BodyAr.GetCustomVersions();

	// The payload: everything a reader parses, covered by the header's size and hash.
	TArray64<uint8> Payload;
	FMemoryWriter64 PayloadAr(Payload, /*bIsPersistent*/ true);
	PayloadAr << MaterialCount;
	Versions.Serialize(PayloadAr);
	PayloadAr.Serialize(Body.GetData(), Body.Num());

	TArray64<uint8> Out;
	FMemoryWriter64 Ar(Out, /*bIsPersistent*/ true);
	Ar.Serialize(const_cast<ANSICHAR*>(Magic), sizeof(Magic));
	uint32 Version = FormatVersion;
	Ar << Version;
	int64 PayloadSize = Payload.Num();
	Ar << PayloadSize;
	uint64 PayloadHash = FXxHash64::HashBuffer(Payload.GetData(), Payload.Num()).Hash;
	Ar << PayloadHash;
	Ar.Serialize(Payload.GetData(), Payload.Num());

	if (!FFileHelper::SaveArrayToFile(Out, *Path))
	{
		OutError = FString::Printf(TEXT("Could not write mesh sidecar '%s'."), *Path);
		return false;
	}
	return true;
}

bool ReadMeshSidecar(const FString& Path, UE::Geometry::FDynamicMesh3& OutMesh, int32& OutMaterialCount, FString& OutError)
{
	TArray64<uint8> Data;
	if (!FFileHelper::LoadFileToArray(Data, *Path))
	{
		OutError = FString::Printf(TEXT("Could not read mesh sidecar '%s'."), *Path);
		return false;
	}

	FMemoryReaderView Ar(MakeMemoryView(Data), /*bIsPersistent*/ true);
	ANSICHAR ReadMagic[8] = {};
	uint32 Version = 0;
	if (Data.Num() < HeaderSize)
	{
		OutError = TEXT("Mesh sidecar is truncated.");
		return false;
	}
	Ar.Serialize(ReadMagic, sizeof(ReadMagic));
	Ar << Version;
	if (FMemory::Memcmp(ReadMagic, Magic, sizeof(Magic)) != 0 || Version != FormatVersion)
	{
		OutError = TEXT("Not a mesh sidecar, or an unknown sidecar version.");
		return false;
	}
	// The payload is checked whole before any of it is parsed: a damaged count
	// would otherwise ask for a giant allocation, or decode to a mesh whose
	// indices point outside their arrays.
	int64 PayloadSize = 0;
	uint64 PayloadHash = 0;
	Ar << PayloadSize;
	Ar << PayloadHash;
	if (PayloadSize != Data.Num() - HeaderSize
		|| FXxHash64::HashBuffer(Data.GetData() + HeaderSize, PayloadSize).Hash != PayloadHash)
	{
		OutError = TEXT("Mesh sidecar is corrupt.");
		return false;
	}
	Ar << OutMaterialCount;

	FCustomVersionContainer Versions;
	Versions.Serialize(Ar);
	for (const FCustomVersion& Saved : Versions.GetAllVersions())
	{
		const TOptional<FCustomVersion> Current = FCurrentCustomVersions::Get(Saved.Key);
		if (!Current.IsSet() || Saved.Version > Current->Version)
		{
			OutError = FString::Printf(TEXT("Mesh sidecar was written by a newer engine (%s v%d)."),
				*Saved.GetFriendlyName().ToString(), Saved.Version);
			return false;
		}
	}
	Ar.SetCustomVersions(Versions);

	OutMesh.Serialize(Ar);
	// A payload that hashes right can still come from a broken writer: it must
	// end where the file does and decode to a consistent mesh. Permissive: op
	// output can have bowtie vertices, which the default options refuse.
	if (Ar.IsError() || Ar.Tell() != Data.Num()
		|| !OutMesh.CheckValidity(UE::Geometry::FDynamicMesh3::FValidityOptions::Permissive(), UE::Geometry::EValidityCheckFailMode::ReturnOnly))
	{
		OutError = TEXT("Mesh sidecar is corrupt.");
		return false;
	}
	IFileManager::Get().SetTimeStamp(*Path, FDateTime::UtcNow());
	return true;
}

FString HashFile(const FString& Path)
{
	TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path));
	if (!Reader)
	{
		return FString();
	}
	FSHA1 Sha;
	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(1 << 20);
	for (int64 Remaining = Reader->TotalSize(); Remaining > 0;)
	{
		const int64 Chunk = FMath::Min<int64>(Remaining, Buffer.Num());
		Reader->Serialize(Buffer.GetData(), Chunk);
		if (Reader->IsError())
		{
			return FString();
		}
		Sha.Update(Buffer.GetData(), uint64(Chunk));
		Remaining -= Chunk;
	}
	Sha.Final();
	FSHAHash Hash;
	Sha.GetHash(Hash.Hash);
	return Hash.ToString().ToLower();
}

FString SidecarPathForHash(const FString& Sha1)
{
	return FPaths::Combine(StoreDir(), Sha1 + TEXT(".") + SidecarExtension);
}

FString FileMeshSidecar(const FString& GlbPath, const UE::Geometry::FDynamicMesh3& Mesh, int32 MaterialCount)
{
	const FString Sha1 = HashFile(GlbPath);
	if (Sha1.IsEmpty())
	{
		return FString();
	}
	// Every write has its own temp file, so two jobs filing the same GLB at once
	// do not write into one file. Either one's sidecar describes that GLB.
	const FString StorePath = SidecarPathForHash(Sha1);
	const FString TempPath = StorePath + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TempSuffix;
	FString Error;
	if (WriteMeshSidecar(TempPath, Mesh, MaterialCount, Error)
		&& IFileManager::Get().Move(*StorePath, *TempPath, /*Replace*/ true, /*EvenIfReadOnly*/ true, /*Attributes*/ false, /*bDoNotRetryOrError*/ true))
	{
		return StorePath;
	}
	IFileManager::Get().Delete(*TempPath, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	// The move fails when another job filed this GLB first and a reader has it open.
	return IFileManager::Get().FileExists(*StorePath) ? StorePath : FString();
}

void PruneSidecarStore()
{
	const FString Dir = StoreDir();
	const FDateTime Now = FDateTime::UtcNow();
	auto DeleteOlderThan = [&Dir, Now](const FString& Pattern, double Days)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / Pattern), /*Files*/ true, /*Dirs*/ false);
		for (const FString& File : Files)
		{
			const FString Path = Dir / File;
			const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*Path);
			if (Stamp != FDateTime::MinValue() && (Now - Stamp).GetTotalDays() > Days)
			{
				IFileManager::Get().Delete(*Path, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
			}
		}
	};
	DeleteOlderThan(FString(TEXT("*.")) + SidecarExtension, UnusedDaysBeforePrune);
	// Temp files from writes the editor did not live to finish.
	DeleteOlderThan(FString(TEXT("*")) + TempSuffix, 1.0);
}
}
