// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/PropertyBag.h"

struct FAnimNextParamType;

namespace UE::UAF::Private
{
	// Writes InValue, a value of InType, into InDestination, converting it if the types differ.
	// If it can't convert, the destination is left unchanged. Enum values may be passed at any integer width.
	UAF_API EPropertyBagResult CopyVariableToProperty(const FAnimNextParamType& InType, TConstArrayView<uint8> InValue, const FProperty* InDestination, uint8* OutMemory);

	// Converts a variable value between compatible bag types (numerics, bool, byte, enum,
	// name, string and arrays thereof) with property-bag getter semantics; returns
	// TypeMismatch for unsupported combinations. OutResult must point at valid,
	// initialized storage of the destination type.
	EPropertyBagResult GetVariableFromMismatchedType(const FProperty* InProperty, const FAnimNextParamType& InSrcType, const FAnimNextParamType& InDestType, const uint8* InAddress, uint8* OutResult, const FProperty* InDestProperty = nullptr);

	// Copies a value from one property into another, converting it if possible & needed. Numbers and bools that a variable can't
	// hold (e.g. int8, bitfield bools) convert by value with the same rules. Returns false if the pair can't be converted.
	// Used by all binding systems: sub-property / function bindings / variable writes
	bool CopyPropertyValueCoerced(const FProperty* InSrcProperty, const void* InSrcAddress, const FProperty* InDestProperty, void* OutDestAddress);

	// Property describing a value of InType, cached by the engine per type. Null if the type can't be described.
	const FProperty* FindOrCreateProperty(const FAnimNextParamType& InType);
}
