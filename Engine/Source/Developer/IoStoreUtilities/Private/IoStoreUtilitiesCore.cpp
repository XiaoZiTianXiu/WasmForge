// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreUtilitiesCore.h"

#include "IO/IoStatus.h"
#include "Misc/ByteSwap.h"
#include "Misc/Paths.h"

namespace UE::IoStore::Private
{

EContainerChunkType GetContainerChunkTypeFromChunkId(const FIoChunkId& ChunkId)
{
	// See SavePackage2.cpp for how some chunk types encode the optional-segment cook
	// realm in bytes [8..9] of the chunk ID (network-order uint16 MultiOutputIndex,
	// set to 1 when bIsOptionalRealm).
	uint16 MultiOutputIndex = 0;
	FMemory::Memcpy(&MultiOutputIndex, &ChunkId.GetData()[8], sizeof(uint16));
	const bool bOptionalSegment = NETWORK_ORDER16(MultiOutputIndex) > 0;

	switch (ChunkId.GetChunkType())
	{
		case EIoChunkType::ExportBundleData:
			return bOptionalSegment
				? EContainerChunkType::OptionalSegmentPackageData
				: EContainerChunkType::PackageData;
		case EIoChunkType::BulkData:
			return bOptionalSegment
				? EContainerChunkType::OptionalSegmentBulkData
				: EContainerChunkType::BulkData;
		case EIoChunkType::OptionalBulkData:		return EContainerChunkType::OptionalBulkData;
		case EIoChunkType::MemoryMappedBulkData:	return EContainerChunkType::MemoryMappedBulkData;
		case EIoChunkType::ShaderCodeLibrary:		return EContainerChunkType::ShaderCodeLibrary;
		case EIoChunkType::ShaderCode:				return EContainerChunkType::ShaderCode;
		default:									return EContainerChunkType::Invalid;
	}
}

FCookedFileStatMap::FCookedFileStatMap()
{
	Extensions.Emplace(TEXT(".umap"), FCookedFileStatData::PackageHeader);
	Extensions.Emplace(TEXT(".uasset"), FCookedFileStatData::PackageHeader);
	Extensions.Emplace(TEXT(".uexp"), FCookedFileStatData::PackageData);
	Extensions.Emplace(TEXT(".ubulk"), FCookedFileStatData::BulkData);
	Extensions.Emplace(TEXT(".uptnl"), FCookedFileStatData::OptionalBulkData);
	Extensions.Emplace(TEXT(".m.ubulk"), FCookedFileStatData::MemoryMappedBulkData);
	Extensions.Emplace(*FString::Printf(TEXT(".uexp%s"), FFileRegion::RegionsFileExtension), FCookedFileStatData::Regions);
	Extensions.Emplace(*FString::Printf(TEXT(".uptnl%s"), FFileRegion::RegionsFileExtension), FCookedFileStatData::Regions);
	Extensions.Emplace(*FString::Printf(TEXT(".ubulk%s"), FFileRegion::RegionsFileExtension), FCookedFileStatData::Regions);
	Extensions.Emplace(*FString::Printf(TEXT(".m.ubulk%s"), FFileRegion::RegionsFileExtension), FCookedFileStatData::Regions);
	Extensions.Emplace(TEXT(".ushaderbytecode"), FCookedFileStatData::ShaderLibrary);
	Extensions.Emplace(TEXT(".o.umap"), FCookedFileStatData::OptionalSegmentPackageHeader);
	Extensions.Emplace(TEXT(".o.uasset"), FCookedFileStatData::OptionalSegmentPackageHeader);
	Extensions.Emplace(TEXT(".o.uexp"), FCookedFileStatData::OptionalSegmentPackageData);
	Extensions.Emplace(TEXT(".o.ubulk"), FCookedFileStatData::OptionalSegmentBulkData);
}

void FCookedFileStatMap::Add(const TCHAR* Path, int64 FileSize)
{
	FString NormalizedPath(Path);
	FPaths::NormalizeFilename(NormalizedPath);

	FStringView NormalizePathView(NormalizedPath);
	int32 ExtensionStartIndex = GetFullExtensionStartIndex(NormalizePathView);
	if (ExtensionStartIndex < 0)
	{
		return;
	}
	FStringView Extension = NormalizePathView.RightChop(ExtensionStartIndex);
	const FCookedFileStatData::EFileType* FindFileType = FindFileTypeFromExtension(Extension);
	if (!FindFileType)
	{
		return;
	}

	FCookedFileStatData& CookedFileStatData = Map.Add(MoveTemp(NormalizedPath));
	CookedFileStatData.FileType = *FindFileType;
	CookedFileStatData.FileSize = FileSize;
}

const FCookedFileStatData* FCookedFileStatMap::Find(FStringView NormalizedPath) const
{
	return Map.FindByHash(GetTypeHash(NormalizedPath), NormalizedPath);
}

void FCookedFileStatMap::IterateFiles(FCookedFileStatMap::FVisitor&& Visit) const
{
	for (const TPair<FString, FCookedFileStatData>& Kv : Map)
	{
		Visit(Kv.Key, Kv.Value);
	}
}

const FCookedFileStatData::EFileType* FCookedFileStatMap::FindFileTypeFromExtension(const FStringView& Extension)
{
	for (const auto& Pair : Extensions)
	{
		if (Pair.Key == Extension)
		{
			return &Pair.Value;
		}
	}
	return nullptr;
}

uint32 GetTypeHash(const FIoStoreOrderingOptions& OrderingOptions)
{
	uint32 Hash = ::GetTypeHash(OrderingOptions.bClusterByOrderFilePriority);
	Hash = HashCombine(Hash, ::GetTypeHash(OrderingOptions.bAlphaSortClusterPackageLists));
	Hash = HashCombine(Hash, ::GetTypeHash(OrderingOptions.bPlaceShadersAtEnd));
	Hash = HashCombine(Hash, ::GetTypeHash(OrderingOptions.FallbackOrderMode));
	return Hash;
}

int32 GetFullExtensionStartIndex(FStringView Path)
{
	int32 ExtensionStartIndex = -1;
	for (int32 Index = Path.Len() - 1; Index >= 0; --Index)
	{
		// Check if we reached the end of the filename
		if (FPathViews::IsSeparator(Path[Index]))
		{
			break;
		}
		else if (Path[Index] == '.')
		{
			if (ExtensionStartIndex != -1)
			{
				// As we have already found a '.' we need to check for the cooked index
				FStringView Extension = Path.SubStr(Index + 1, (ExtensionStartIndex - Index) - 1);
				if (UE::String::IsNumericOnlyDigits(Extension))
				{
					return ExtensionStartIndex;
				}
			}

			ExtensionStartIndex = Index;
		}
	}
	return ExtensionStartIndex;
}

FStringView GetFullExtension(FStringView Path)
{
	int32 ExtensionStartIndex = GetFullExtensionStartIndex(Path);
	if (ExtensionStartIndex < 0)
	{
		return FStringView();
	}
	else
	{
		return Path.RightChop(ExtensionStartIndex);
	}
}

} // namespace UE::IoStore::Private
