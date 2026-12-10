// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Serialization/StructuredArchive.h"
#include "Variables/AnimNextVariableReference.h"

#include "UAFInputVariableReference.generated.h"

struct FPropertyTag;

// A reference to an Input-scope variable on an Input-capable provider asset
// (UUAFSharedVariables or UUAFSystem).
//
// APIs typed against it (UUAFComponent native and Blueprint surfaces) state that they
// operate on the external side of the gameplay/animation boundary. It is not a trust
// boundary: a hand-constructed reference to a non-Input variable still fails the
// runtime scope check.
USTRUCT(BlueprintType)
struct FUAFInputVariableReference : public FAnimNextVariableReference
{
	GENERATED_BODY()

	FUAFInputVariableReference() = default;

	// Wraps an existing reference. The wrapped reference should target an Input-scope
	// variable; non-Input targets are rejected at runtime.
	explicit FUAFInputVariableReference(const FAnimNextVariableReference& InReference)
		: FAnimNextVariableReference(InReference)
	{
	}

	// Create a reference to an Input variable declared on the given provider asset
	static FUAFInputVariableReference FromName(FName InName, const UObject* InProviderAsset)
	{
		return FUAFInputVariableReference(FAnimNextVariableReference::FromName(InName, InProviderAsset));
	}
	
	// Allows upgrading from a FAnimNextVariableReference to FUAFInputVariableReference without loss of data.
	UAF_API bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot);
};

// Struct ops traits are not inherited; re-declare the base's set
template<>
struct TStructOpsTypeTraits<FUAFInputVariableReference> : public TStructOpsTypeTraitsBase2<FUAFInputVariableReference>
{
	enum
	{
#if WITH_EDITOR
		WithSerializer = true,
		WithPostSerialize = true,
		WithIdentical = true,
#endif
		WithStructuredSerializeFromMismatchedTag = true,
	};
};
