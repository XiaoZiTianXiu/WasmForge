// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StringView.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UniversalObjectLocatorFwd.h"
#include "AnimGenOfflineComponentLocator.generated.h"

class AActor;
class UActorComponent;
class USkeletalMeshComponent;

/** Component identity relative to an actor. Intermediate entries identify child actor components. */
USTRUCT()
struct ANIMGENOFFLINERUNTIME_API FAnimGenOfflineComponentLocator
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FName> ComponentPath;

	/** Captures only reproducible component names or reflected component properties. */
	bool InitializeFromComponent(const AActor& Actor, const USkeletalMeshComponent& Component);
	USkeletalMeshComponent* ResolveComponent(const AActor& Actor) const;
	bool IsEmpty() const;

	static UE::UniversalObjectLocator::TFragmentTypeHandle<FAnimGenOfflineComponentLocator> FragmentType;
	UE::UniversalObjectLocator::FResolveResult Resolve(const UE::UniversalObjectLocator::FResolveParams& Params) const;
	UE::UniversalObjectLocator::FInitializeResult Initialize(const UE::UniversalObjectLocator::FInitializeParams& Params);
	void ToString(FStringBuilderBase& OutStringBuilder) const;
	UE::UniversalObjectLocator::FParseStringResult TryParseString(FStringView InString, const UE::UniversalObjectLocator::FParseStringParams& Params);
	static uint32 ComputePriority(const UObject* Object, const UObject* Context);

	friend bool operator==(const FAnimGenOfflineComponentLocator& Left, const FAnimGenOfflineComponentLocator& Right)
	{
		return Left.ComponentPath == Right.ComponentPath;
	}

	friend uint32 GetTypeHash(const FAnimGenOfflineComponentLocator& Locator)
	{
		uint32 Hash = 0;
		for (FName ComponentName : Locator.ComponentPath)
		{
			Hash = HashCombine(Hash, GetTypeHash(ComponentName));
		}
		return Hash;
	}
};

template<>
struct TStructOpsTypeTraits<FAnimGenOfflineComponentLocator> : TStructOpsTypeTraitsBase2<FAnimGenOfflineComponentLocator>
{
	enum
	{
		WithIdenticalViaEquality = true,
	};
};
