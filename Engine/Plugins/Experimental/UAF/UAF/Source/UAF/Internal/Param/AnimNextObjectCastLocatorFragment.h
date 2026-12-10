// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UniversalObjectLocatorFwd.h"
#include "AnimNextObjectCastLocatorFragment.generated.h"

USTRUCT()
struct FAnimNextObjectCastLocatorFragment
{
	GENERATED_BODY()

	FAnimNextObjectCastLocatorFragment() = default;

	explicit FAnimNextObjectCastLocatorFragment(UClass* InClass);

	// Path to the class to cast to
	UPROPERTY()
	FSoftObjectPath Path;

	UAF_API static UE::UniversalObjectLocator::TFragmentTypeHandle<FAnimNextObjectCastLocatorFragment> FragmentType;

	friend uint32 GetTypeHash(const FAnimNextObjectCastLocatorFragment& A)
	{
		return GetTypeHash(A.Path);
	}

	friend bool operator==(const FAnimNextObjectCastLocatorFragment& A, const FAnimNextObjectCastLocatorFragment& B)
	{
		return A.Path == B.Path;
	}

	UE::UniversalObjectLocator::FResolveResult Resolve(const UE::UniversalObjectLocator::FResolveParams& Params) const;
	UE::UniversalObjectLocator::FInitializeResult Initialize(const UE::UniversalObjectLocator::FInitializeParams& InParams);
	UAF_API void ToString(FStringBuilderBase& OutStringBuilder) const;
	UE::UniversalObjectLocator::FParseStringResult TryParseString(FStringView InString, const UE::UniversalObjectLocator::FParseStringParams& Params);
	static uint32 ComputePriority(const UObject* Object, const UObject* Context);
};

template<>
struct TStructOpsTypeTraits<FAnimNextObjectCastLocatorFragment> : public TStructOpsTypeTraitsBase2<FAnimNextObjectCastLocatorFragment>
{
	enum
	{
		WithIdenticalViaEquality = true,
	};
};