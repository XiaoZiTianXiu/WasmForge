// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM.h"
#include "Misc/UEOps.h"
#include "Templates/UnrealTypeTraits.h"
#include "UObject/ObjectMacros.h"
#include "UObject/RemoteObjectTypes.h"

#include <atomic>

#include "GloballyUniqueHandleBase.generated.h"

/**
 * Base USTRUCT for globally-unique handles. The implementation pairs a per-process
 * monotonic counter (Handle) with the server that generated it (GeneratedByServerId)
 * so handles remain distinguishable across a multi-server cluster.
 *
 * Use this base for handles that reference entries in SubSystems / managers that
 * do NOT migrate between servers (e.g. FTimerManager, UMusicTimerManager). For
 * handles whose uniqueness is scoped to an owning UObject that itself migrates,
 * use FOwnerUniqueHandleBase instead — that avoids carrying a redundant
 * FRemoteServerId since owner identity already disambiguates across servers.
 *
 * Uniqueness scope: globally unique within a single multi-server cluster. If this ever
 * needs to cross cluster boundaries, the identity qualifier (currently FRemoteServerId)
 * has to grow a cluster discriminator.
 *
 * Derived handles MUST invoke UE_DECLARE_GLOBALLY_UNIQUE_HANDLE(T) in their body.
 * Skipping the macro yields a type that fails to compile when used in TSet/TMap or
 * compared (expected use cases).
 */
USTRUCT()
struct FGloballyUniqueHandleBase
{
	GENERATED_BODY()

	bool IsValid() const
	{ 
		return bIsValid;
	}

	void Invalidate()
	{
		bIsValid = false;
	}

	FString ToString() const
	{
		return FString::Printf(TEXT("%s-%s-%llu"),
			bIsValid ? TEXT("valid") : TEXT("invalid"),
		   	*GeneratedByServerId.ToString(),
		   	HandleValue);
	}

	friend FArchive& operator<<(FArchive& Ar, FGloballyUniqueHandleBase& Value)
	{
		uint8 bIsValidLocal = Value.bIsValid;
		Ar.SerializeBits(&bIsValidLocal, 1);
		Value.bIsValid = bIsValidLocal;

		Ar << Value.HandleValue;
		Ar << Value.GeneratedByServerId;
		return Ar;
	}

protected:
	uint64 GetHandleValue() const
	{
		return HandleValue;
	}

	FRemoteServerId GetGeneratedByServerId() const
	{
		return GeneratedByServerId;
	}

	void SetHandleValue(uint64 NewHandleValue)
	{
		HandleValue = NewHandleValue;
		bIsValid = true;
	}

	void SetGeneratedByServerId(FRemoteServerId NewGeneratedByServerId)
	{
		GeneratedByServerId = NewGeneratedByServerId;
		bIsValid = true;
	}

	/**
	 * Generate a fresh Handle value from the given counter and record the local server's id.
	 * Derived classes should expose a factory function that uses this for initialization.
	 */
	void GenerateFromCounter(std::atomic<uint64>& Counter)
	{
		// The atomic increment runs in UE_AUTORTFM_OPEN so it survives a
		// transaction abort (counter gaps are benign); the writes to Handle and
		// GeneratedByServerId remain in closed code so they roll back with the
		// enclosing transaction if it aborts.
		uint64 Next = 0;
		UE_AUTORTFM_OPEN
		{
			Next = Counter.fetch_add(1, std::memory_order_relaxed) + 1;
			if (Next == 0)
			{
				// Reserve 0 for invalid; on 64-bit wrap, skip past it.
				Next = Counter.fetch_add(1, std::memory_order_relaxed) + 1;
			}
		};
		SetHandleValue(Next);
		SetGeneratedByServerId(FRemoteServerId::GetLocalServerId());
	}

private:
	/**
	 * A generated value that should be unique to the local process. Legacy assets saved with a
	 * "Handle" UPROPERTY of a different type can absorb the legacy tag silently via deprecation.
	 */
	UPROPERTY(Transient)
	uint64 HandleValue = 0;

	/**
	 * Marks which Server this handle generated on.
	 * This allows multiple processes (servers) to concurrently generate Handle values while being distinct.
	 */
	UPROPERTY(Transient)
	FRemoteServerId GeneratedByServerId;

	/** 
	 * Explicitly marks the handle as valid or invalid without modifying the identifiers above.
	 */
	UPROPERTY(Transient)
	uint8 bIsValid : 1 = false;
};

/**
 * Emits UEOpEquals (which UEOps uses to synthesize == and !=), GetTypeHash, and Invalidate for a
 * handle derived from FGloballyUniqueHandleBase.
 *
 * The macro does NOT emit a GenerateNewHandle factory. Every derived handle supplies its own factory
 * — this keeps the call-site semantics explicit and prevents a footgun where a generated zero-arg
 * factory silently produces an incomplete handle for types that carry extra state beyond the base.
 */
#define UE_DECLARE_GLOBALLY_UNIQUE_HANDLE(HandleType)                                            \
	static_assert(TIsDerivedFrom<HandleType, FGloballyUniqueHandleBase>::Value,                  \
		#HandleType " must derive from FGloballyUniqueHandleBase");                              \
	bool UEOpEquals(const HandleType& Other) const                                               \
	{ return GetHandleValue() == Other.GetHandleValue() && GetGeneratedByServerId() == Other.GetGeneratedByServerId(); } \
	[[nodiscard]] friend uint32 GetTypeHash(const HandleType& H)                                 \
	{ return HashCombine(::GetTypeHash(H.GetHandleValue()), H.GetGeneratedByServerId().GetTypeHash()); }   \
