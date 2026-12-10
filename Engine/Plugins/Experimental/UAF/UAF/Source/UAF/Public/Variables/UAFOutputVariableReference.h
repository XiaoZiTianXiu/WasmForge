// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Variables/AnimNextVariableReference.h"
#include "UAFOutputVariableReference.generated.h"

// Read-only gameplay reference to an animation-authored Output. Constructing this
// type is not authorization: the runtime still validates the provider declaration.
USTRUCT(BlueprintType)
struct FUAFOutputVariableReference : public FAnimNextVariableReference
{
	GENERATED_BODY()

	FUAFOutputVariableReference() = default;

	explicit FUAFOutputVariableReference(const FAnimNextVariableReference& InReference)
		: FAnimNextVariableReference(InReference)
	{
	}

	[[nodiscard]] static FUAFOutputVariableReference FromName(FName InName, const UObject* InProvider)
	{
		return FUAFOutputVariableReference(FAnimNextVariableReference::FromName(InName, InProvider));
	}
};

template<>
struct TStructOpsTypeTraits<FUAFOutputVariableReference> : TStructOpsTypeTraitsBase2<FUAFOutputVariableReference>
{
#if WITH_EDITOR
	enum
	{
		WithSerializer = true,
		WithPostSerialize = true,
		WithIdentical = true,
	};
#endif
};
