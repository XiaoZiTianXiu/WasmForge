// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "E2E/MTFActorHandle.h"
#include "Net/NetIDVariant.h"
#include "UObject/SoftObjectPath.h"

#include "MTFObjectHandle.generated.h"

class UObject;
class UWorld;

// Cross-process identity for any replicated UObject. For worker-internal scratch use a raw pointer inside Server/Client->RunInline; Iris does not track non-replicated objects.
USTRUCT(MinimalAPI, BlueprintType)
struct FMTFObjectHandle
{
	GENERATED_BODY()

	UPROPERTY()
	TWeakObjectPtr<UObject> ServerObject;

	UPROPERTY()
	EMTFRoleMask RoleMask = EMTFRoleMask::None;

	// Set when FromObject() saw a non-null UObject. Lets IsValid() reflect "operation
	// succeeded on the origin" across the wire, where ServerObject has been dropped.
	UPROPERTY()
	bool bHasServerObject = false;

	// Full path on the origin process; resolves only on the process that owns the object.
	UPROPERTY()
	FSoftObjectPath ServerObjectPath;

	// FNetIDVariant isn't USTRUCT-reflected; ships via its own FArchive operator.
	UE::Net::FNetIDVariant NetID;

	// Set when FromObject() captured an object that has no NetID of its own (replicated subobjects that lack their own net handle). Holds the NetID of the first ancestor that does have one. Same wire-shipping pattern as NetID.
	UE::Net::FNetIDVariant ParentNetID;

	// Paired with ParentNetID: leaf class of the sub-component. (ParentNetID, SubComponentClass) is a unique identity because callers enforce at most one sub-component of a given class per parent.
	UPROPERTY()
	FSoftClassPath SubComponentClassPath;

	// Identity, not liveness. Use UMTFBuiltInClientOps::ObjectExists for liveness.
	MODULARTESTFRAMEWORK_API bool IsValid() const;

	static MODULARTESTFRAMEWORK_API FMTFObjectHandle FromObject(UObject* Object, EMTFRoleMask InRoleMask);
	static MODULARTESTFRAMEWORK_API FMTFObjectHandle FromNetID(const UE::Net::FNetIDVariant& InNetID, EMTFRoleMask InResidence);

	MODULARTESTFRAMEWORK_API UObject* ResolveBase(UWorld* TargetWorld) const;

	// Resolves the leaf NetID through the bridge, or the parent's sub-component of the recorded class. Skips ResolveBase's name-based fallbacks, which can name a different live actor in the target world and wedge negative waits.
	MODULARTESTFRAMEWORK_API UObject* ResolveByNetIdentity(UWorld* TargetWorld) const;

	// Re-derives NetID from the live UObject in TargetWorld. Call after a mutating cross-process op when the underlying object may have been reparented or re-registered. World-less subobjects stay empty (Iris doesn't track them).
	MODULARTESTFRAMEWORK_API void Refresh(UWorld* TargetWorld);

	template <typename T>
	T* Resolve(UWorld* TargetWorld) const
	{
		return Cast<T>(ResolveBase(TargetWorld));
	}

	MODULARTESTFRAMEWORK_API bool Serialize(FArchive& Ar);

	MODULARTESTFRAMEWORK_API bool operator==(const FMTFObjectHandle& Other) const;
	MODULARTESTFRAMEWORK_API bool operator!=(const FMTFObjectHandle& Other) const;
};

template<>
struct TStructOpsTypeTraits<FMTFObjectHandle> : public TStructOpsTypeTraitsBase2<FMTFObjectHandle>
{
	enum { WithSerializer = true };
};
