// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/StagedExportFile.h"

#include "Containers/Array.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "LogAssetProvenance.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Paths.h"

namespace UE::AssetProvenance::StagedExportFileDetail
{
constexpr int64 CopyChunkSize = 1024 * 1024;
}

namespace UE::AssetProvenance
{
TUniquePtr<FStagedExportFile> FStagedExportFile::Create()
{
	const FString Directory = FPaths::ProjectIntermediateDir() / TEXT("Provenance");
	IFileManager::Get().MakeDirectory(*Directory, /*Tree*/ true);

	FString Path = FPaths::CreateTempFilename(*Directory, TEXT("Export"), TEXT(".tmp"));
	TUniquePtr<IFileHandle> Handle(FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*Path, /*bAppend*/ false, /*bAllowRead*/ true));
	if (!Handle)
	{
		UE_LOGF(LogAssetProvenance, Warning, "'%ls' could not be created to sign an export into.", *Path);
		return nullptr;
	}

	return TUniquePtr<FStagedExportFile>(new FStagedExportFile(MoveTemp(Path), MoveTemp(Handle)));
}

FStagedExportFile::FStagedExportFile(FString InPath, TUniquePtr<IFileHandle> InHandle)
	: Path(MoveTemp(InPath))
	, Handle(MoveTemp(InHandle))
{
	check(Handle);
}

FStagedExportFile::~FStagedExportFile()
{
	// Closed first: the file cannot be deleted while it is open.
	Handle.Reset();
	IFileManager::Get().Delete(*Path);
}

bool FStagedExportFile::CopyTo(IFileHandle& InDestination) const
{
	const int64 Size = Handle->Size();
	if (!Handle->Seek(0))
	{
		UE_LOGF(LogAssetProvenance, Warning, "Could not read back the export signed into '%ls'.", *Path);
		return false;
	}

	TArray<uint8> Buffer;
	Buffer.SetNumUninitialized(static_cast<int32>(FMath::Min(Size, StagedExportFileDetail::CopyChunkSize)));
	for (int64 Remaining = Size; Remaining > 0;)
	{
		const int64 ChunkSize = FMath::Min(Remaining, static_cast<int64>(Buffer.Num()));
		if (!Handle->Read(Buffer.GetData(), ChunkSize) || !InDestination.Write(Buffer.GetData(), ChunkSize))
		{
			UE_LOGF(LogAssetProvenance, Warning, "Could not copy the export signed into '%ls' to its destination.", *Path);
			return false;
		}

		Remaining -= ChunkSize;
	}

	return true;
}
}
