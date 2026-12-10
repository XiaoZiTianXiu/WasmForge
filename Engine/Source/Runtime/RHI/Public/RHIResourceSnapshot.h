// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RHI.h"

/** Saves and loads RHI resource snapshots for debugging tools. */
namespace UE::RHIResourceSnapshot
{
	/** Information about the snapshot capture. Fields may be empty. */
	struct FMetadata
	{
		/** Human-readable capture name. */
		FString CaptureName;

		/** Reason or trigger for the capture. */
		FString CaptureReason;

		/** UTC capture time in ISO-8601 format. */
		FString Timestamp;

		/** RHI used during the capture. */
		FString RHIName;

		/** Platform on which the capture was taken. */
		FString PlatformName;

		/** Engine version used during the capture. */
		FString EngineVersion;

		/** Associated output frame, or zero if unavailable. */
		int32 OutputFrameNumber = 0;

		/** Local VRAM budget in bytes, or zero if unavailable. */
		uint64 VRAMBudgetBytes = 0;

		/** Local VRAM usage in bytes, or zero if unavailable. May include untracked allocations. */
		uint64 VRAMUsageBytes = 0;
	};
	
	/** Captured RHI resource statistics and metadata. */
	struct FSnapshot
	{
		/** Capture context. */
		FMetadata Metadata;

		/** Copies of tracked resource statistics. Failed allocations and live RHI references are not included. */
		TArray<TSharedPtr<FRHIResourceStats>> Resources;

		/** Resource size total in bytes. When zero, SaveToFile computes the serialized total from Resources. */
		uint64 TotalResourceSize = 0;
	};

	/**
	 * Saves a snapshot, creating parent directories and replacing the destination file. No extension is added.
	 * Null resource entries are written as empty statistics. OutError is set on failure, if provided.
	 */
	RHI_API bool SaveToFile(const FString& FilePath, const FSnapshot& Snapshot, FString* OutError = nullptr);

	/**
	 * Loads a snapshot written by the current or an older format version. OutSnapshot is replaced on success and may be
	 * modified on failure. OutError is set on failure, if provided.
	 */
	RHI_API bool LoadFromFile(const FString& FilePath, FSnapshot& OutSnapshot, FString* OutError = nullptr);

	/**
	 * Captures tracked resources and saves them to Filename. Fails when RHI_ENABLE_RESOURCE_INFO is disabled. No extension
	 * is added. OutError is set on failure, if provided.
	 */
	RHI_API bool WriteTrackedResourcesToFile(const FString& Filename, const FMetadata& Metadata, FString* OutError = nullptr);
}
