// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RHIResourceSnapshot.h"

#include "HAL/FileManager.h"
#include "RHIFwd.h"
#include "Serialization/NameAsStringProxyArchive.h"

namespace UE::RHIResourceSnapshot
{
	static constexpr uint32 SnapshotMagic = 0x5252534E;

	/** Increment when the layout changes; append and version-gate fields to preserve backward compatibility. */
	static constexpr int32 SnapshotVersion = 1;

	static constexpr int32 MaxSnapshotResourceCount = 1000000;

	static void SetError(FString* OutError, const TCHAR* InError)
	{
		if (OutError)
		{
			*OutError = InError;
		}
	}

	static void SerializeResourceStats(FArchive& Ar, FRHIResourceStats& Stats, const int32 Version)
	{
		Ar << Stats.Name;
		Ar << Stats.OwnerName;
		Ar << Stats.Type;
		Ar << Stats.Flags;
		Ar << Stats.SizeInBytes;
		Ar << Stats.bResident;
		Ar << Stats.bMarkedForDelete;
		Ar << Stats.bTransient;
		Ar << Stats.bStreaming;
		Ar << Stats.bRenderTarget;
		Ar << Stats.bDepthStencil;
		Ar << Stats.bUnorderedAccessView;
		Ar << Stats.bRayTracingAccelerationStructure;
		Ar << Stats.bHasFlags;
	}

	static void SerializeMetadata(FArchive& Ar, FMetadata& Metadata, const int32 Version)
	{
		Ar << Metadata.CaptureName;
		Ar << Metadata.CaptureReason;
		Ar << Metadata.Timestamp;
		Ar << Metadata.RHIName;
		Ar << Metadata.PlatformName;
		Ar << Metadata.EngineVersion;
		Ar << Metadata.OutputFrameNumber;
		Ar << Metadata.VRAMBudgetBytes;
		Ar << Metadata.VRAMUsageBytes;
	}

	bool SaveToFile(const FString& FilePath, const FSnapshot& Snapshot, FString* OutError)
	{
		if (Snapshot.Resources.Num() > MaxSnapshotResourceCount)
		{
			SetError(OutError, TEXT("Snapshot resource count is too large."));
			return false;
		}

		TUniquePtr<FArchive> File(IFileManager::Get().CreateFileWriter(*FilePath));
		if (!File)
		{
			SetError(OutError, TEXT("Failed to create resource snapshot file."));
			return false;
		}

		uint32 Magic = SnapshotMagic;
		int32 Version = SnapshotVersion;
		*File << Magic;
		*File << Version;
		{
			FNameAsStringProxyArchive Archive(*File);

			// const_cast is safe: SerializeMetadata() only reads from Metadata fields
			SerializeMetadata(Archive, const_cast<FMetadata&>(Snapshot.Metadata), Version);

			uint64 TotalResourceSize = Snapshot.TotalResourceSize;
			if (TotalResourceSize == 0)
			{
				for (const TSharedPtr<FRHIResourceStats>& Stats : Snapshot.Resources)
				{
					if (Stats)
					{
						TotalResourceSize += Stats->SizeInBytes;
					}
				}
			}

			Archive << TotalResourceSize;

			int32 ResourceCount = Snapshot.Resources.Num();
			Archive << ResourceCount;
			for (const TSharedPtr<FRHIResourceStats>& Stats : Snapshot.Resources)
			{
				FRHIResourceStats SerializableStats = Stats.IsValid() ? *Stats : FRHIResourceStats{};
				SerializeResourceStats(Archive, SerializableStats, Version);
			}
		}

		File->Close();
		if (File->IsError())
		{
			SetError(OutError, TEXT("Failed while writing resource snapshot file."));
			return false;
		}

		return true;
	}

	bool LoadFromFile(const FString& FilePath, FSnapshot& OutSnapshot, FString* OutError)
	{
		TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*FilePath));
		if (!File)
		{
			SetError(OutError, TEXT("Failed to open resource snapshot file."));
			return false;
		}

		uint32 Magic = 0;
		*File << Magic;
		if (Magic != SnapshotMagic)
		{
			SetError(OutError, TEXT("Invalid resource snapshot file."));
			return false;
		}

		int32 Version = 0;
		*File << Version;
		if (Version <= 0 || Version > SnapshotVersion)
		{
			SetError(OutError, TEXT("Unsupported resource snapshot file version."));
			return false;
		}

		{
			FNameAsStringProxyArchive Archive(*File);

			OutSnapshot = FSnapshot();
			SerializeMetadata(Archive, OutSnapshot.Metadata, Version);
			Archive << OutSnapshot.TotalResourceSize;

			int32 ResourceCount = 0;
			Archive << ResourceCount;
			if (File->IsError())
			{
				SetError(OutError, TEXT("Failed while reading resource snapshot file."));
				return false;
			}

			if (ResourceCount < 0)
			{
				SetError(OutError, TEXT("Invalid resource count in snapshot file."));
				return false;
			}
			if (ResourceCount > MaxSnapshotResourceCount)
			{
				SetError(OutError, TEXT("Snapshot resource count is too large."));
				return false;
			}

			OutSnapshot.Resources.Reserve(ResourceCount);
			for (int32 Index = 0; Index < ResourceCount; ++Index)
			{
				FRHIResourceStats Stats;
				SerializeResourceStats(Archive, Stats, Version);
				if (File->IsError())
				{
					break;
				}
				OutSnapshot.Resources.Add(MakeShared<FRHIResourceStats>(MoveTemp(Stats)));
			}
		}

		if (File->IsError())
		{
			SetError(OutError, TEXT("Failed while reading resource snapshot file."));
			return false;
		}

		return true;
	}

	bool WriteTrackedResourcesToFile(const FString& Filename, const FMetadata& Metadata, FString* OutError)
	{
#if RHI_ENABLE_RESOURCE_INFO
		FSnapshot Snapshot;
		Snapshot.Metadata = Metadata;
		RHIGetTrackedResourceStats(Snapshot.Resources);

		return SaveToFile(Filename, Snapshot, OutError);
#else
		SetError(OutError, TEXT("RHI resource tracking is not enabled in this build."));
		return false;
#endif
	}
}
