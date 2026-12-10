// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Net/NetIDVariant.h"
#include "UObject/SoftObjectPath.h"

#include "MTFActorHandle.generated.h"

class AActor;
class UWorld;

UENUM()
enum class EMTFRoleMask : uint8
{
	None   = 0,
	Server = 1 << 0,
	Client = 1 << 1,
};
ENUM_CLASS_FLAGS(EMTFRoleMask);

// Dual identity: ServerActor is the same-world fast-path; NetID is the wire-stable
// variant used for cross-world / cross-process resolves.
USTRUCT(MinimalAPI, BlueprintType)
struct FActorHandle
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<AActor> ServerActor;

	UPROPERTY()
	EMTFRoleMask RoleMask = EMTFRoleMask::None;

	// Set when FromActor() saw a non-null AActor. Lets IsValid() reflect "spawn succeeded on
	// the origin" across the wire, where ServerActor has been dropped and NetID may not yet
	// be assigned.
	UPROPERTY()
	bool bHasServerActor = false;

	// Full path on the origin process; resolves only on the process that spawned the actor.
	// Fallback when NetID isn't captured synchronously post-spawn.
	UPROPERTY()
	FSoftObjectPath ServerActorPath;

	// FNetIDVariant isn't USTRUCT-reflected; ships via its own FArchive operator.
	UE::Net::FNetIDVariant NetID;

	// Identity, not liveness. After DestroyActor(Handle) this stays true. For liveness use
	// UMTFBuiltInServerOps::ActorExists (or your own op that resolves and checks).
	MODULARTESTFRAMEWORK_API bool IsValid() const;

	static MODULARTESTFRAMEWORK_API FActorHandle FromActor(AActor* Actor, EMTFRoleMask InRoleMask);
	static MODULARTESTFRAMEWORK_API FActorHandle FromNetID(const UE::Net::FNetIDVariant& InNetID, EMTFRoleMask InResidence);

	MODULARTESTFRAMEWORK_API AActor* ResolveBase(UWorld* TargetWorld) const;

	// Re-derives NetID from the live actor in TargetWorld. Call after a mutating cross-process op when the underlying actor may have been reparented or re-registered.
	MODULARTESTFRAMEWORK_API void Refresh(UWorld* TargetWorld);

	template <typename T>
	T* Resolve(UWorld* TargetWorld) const
	{
		return Cast<T>(ResolveBase(TargetWorld));
	}

	MODULARTESTFRAMEWORK_API bool Serialize(FArchive& Ar);
};

template<>
struct TStructOpsTypeTraits<FActorHandle> : public TStructOpsTypeTraitsBase2<FActorHandle>
{
	enum { WithSerializer = true };
};
