// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Serialization/MemoryArchive.h"

class UObject;
struct FLazyObjectPtr;
struct FObjectPtr;
struct FSoftObjectPath;
struct FSoftObjectPtr;
struct FWeakObjectPtr;

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * Longest string a snapshot may carry, which in practice means an object path name. FString and FName
	 * reject a longer one while loading, before allocating for it. Well past the longest real asset path and
	 * past NAME_SIZE, so it bounds a corrupt count without bounding anything legitimate.
	 */
	inline constexpr int64 UAFAnimNodeSnapshotMaxStringLength = 4096;

	/**
	 * The byte level archive under FUAFNetArchive.
	 *
	 * A plain memory archive cannot carry an object reference at all: FMemoryArchive::operator<<(UObject*&)
	 * is a check(0). This one travels references as path names, using FArchiveUObject's static handlers
	 * because FArchiveUObject cannot be inherited alongside a memory archive (both derive FArchive).
	 *
	 * A reference resolves by lookup only. An anim update must not stall on synchronous IO, so an asset
	 * that has since been unloaded comes back null rather than being loaded to satisfy the snapshot.
	 *
	 * One class serves both directions so saving and loading cannot drift apart.
	 */
	class FUAFMemoryArchive : public FMemoryArchive
	{
	public:
		/**
		 * When saving, writes into InBytes from its start, as FMemoryWriter does, growing it as needed.
		 * When loading, reads InBytes without modifying it. Either way InBytes must outlive the archive.
		 */
		UE_API FUAFMemoryArchive(TArray<uint8>& InBytes, bool bInIsSaving);

		using FMemoryArchive::operator<<; // For visibility of the overloads we don't override

		UE_API virtual void Serialize(void* Data, int64 Num) override;
		UE_API virtual int64 TotalSize() override;

		UE_API virtual FArchive& operator<<(UObject*& Value) override;
		UE_API virtual FArchive& operator<<(FWeakObjectPtr& Value) override;
		UE_API virtual FArchive& operator<<(FObjectPtr& Value) override;
		UE_API virtual FArchive& operator<<(FLazyObjectPtr& Value) override;
		UE_API virtual FArchive& operator<<(FSoftObjectPtr& Value) override;
		UE_API virtual FArchive& operator<<(FSoftObjectPath& Value) override;

		UE_API virtual FString GetArchiveName() const override;

	private:
		/** The buffer being written when saving, or read when loading */
		TArray<uint8>& Bytes;
	};
}

#undef UE_API
