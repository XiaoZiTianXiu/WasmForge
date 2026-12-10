// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Misc/EnumClassFlags.h"
#include "RigPromise.h"

#include "RigPromiseStore.generated.h"

#define UE_API CONTROLRIG_API

namespace UE::ControlRig::Promises
{
	/** Returns true if the promise system is enabled */
	UE_API bool ArePromisesEnabled();
}

/** Flags for the rig promise store */
UENUM(Flags)
enum class ERigPromiseStoreFlags : uint8
{
	CRP_None = 0,

	/** Set when the store was ever initialized. */
	CRP_Initialized = 1 << 0,

	/** Set when the store's spawned promise IDs are stable ones; a store without it holds IDs drawn at random. */
	CRP_StableIDs = 1 << 1
};
ENUM_CLASS_FLAGS(ERigPromiseStoreFlags);

/** Store for tenable and untenable promises. */
USTRUCT()
struct FRigPromiseStore
{
	GENERATED_BODY()

	[[nodiscard]] UE_API bool ArePromisesEqual(const FRigPromiseStore& InOther) const;

#if WITH_EDITOR
	/** Sets the stored promises */
	UE_API void SetPromises(
		const TArray<FRigPromise>& InTenablePromises,
		const TArray<FRigPromise>& InUntenablePromises);
#endif

	/** Returns promises for elements that are guaranteed to be constructed */
	const TArray<FRigPromise>& GetTenablePromises() const
	{
		return TenablePromises;
	}

	/** Returns promises for elements that are not guaranteed to be constructed */
	const TArray<FRigPromise>& GetUntenablePromises() const
	{
		return UntenablePromises;
	}

#if WITH_EDITORONLY_DATA
	/** Returns flags for this store */
	ERigPromiseStoreFlags GetFlags() const
	{
		return Flags;
	}

	/** Returns the short label each promise was ever given, by key, so a derivation gives it the same one again. */
	const TMap<FRigPromiseKey, FName>& GetShortLabels() const
	{
		return ShortLabels;
	}

	void SetShortLabels(TMap<FRigPromiseKey, FName> InShortLabels)
	{
		ShortLabels = MoveTemp(InShortLabels);
	}

	/** Records that this store's spawned promise IDs are stable ones, so a later derivation need not re-key them. */
	void MarkStableIDs()
	{
		EnumAddFlags(Flags, ERigPromiseStoreFlags::CRP_StableIDs);
	}
#endif

private:
#if WITH_EDITORONLY_DATA
	UPROPERTY()
	ERigPromiseStoreFlags Flags = ERigPromiseStoreFlags::CRP_None;

	/**
	 * Every short label a promise of this rig was given, kept after the promise goes so it gets the same one back.
	 * Kept apart from the promises so remembering a name never reads as the promises changing.
	 */
	UPROPERTY()
	TMap<FRigPromiseKey, FName> ShortLabels;
#endif

	/** Promises for elements that are guaranteed to be constructed */
	UPROPERTY()
	TArray<FRigPromise> TenablePromises;

	/** Promises for elements that are not guaranteed to be constructed */
	UPROPERTY()
	TArray<FRigPromise> UntenablePromises;
};

#undef UE_API
