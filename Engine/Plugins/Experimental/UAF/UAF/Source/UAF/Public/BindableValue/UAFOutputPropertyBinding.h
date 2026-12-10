// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Param/ParamType.h"
#include "PropertyBindingPath.h"
#include "Variables/AnimNextVariableReference.h"
#include "UAFOutputPropertyBinding.generated.h"

UENUM()
enum class EUAFBindingTargetType : uint8
{
	Variable,
	SubProperty,
};

// A writable destination, not a value source. Input-scope variables and functions
// are never valid destinations. Internal/Local visibility is resolved by the instance.
USTRUCT()
struct FUAFOutputPropertyBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Binding")
	FAnimNextVariableReference TargetVariable;

	UPROPERTY(EditAnywhere, Category = "Binding")
	FPropertyBindingPath SubPropertyPath;

	UPROPERTY(EditAnywhere, Category = "Binding")
	EUAFBindingTargetType TargetType = EUAFBindingTargetType::Variable;

	// Builds a destination for InVariable, or for the field at InFieldPath inside it.
	static UAF_API FUAFOutputPropertyBinding Make(const FAnimNextVariableReference& InVariable, TConstArrayView<FName> InFieldPath = {});

	// Returns null for forbidden paths (object indirection, indexed containers,
	// dynamic/instanced-struct traversal), as well as missing fields.
	UAF_API const FProperty* ResolveTargetProperty() const;

	// Optionally advances InOutMemory to the resolved destination.
	UAF_API const FProperty* ResolveTargetProperty(const FProperty* InRootProperty, uint8** InOutMemory = nullptr) const;

	// Resolves a nested value-struct destination using the standard property path resolver.
	// The address is only changed after the complete path passes writable-access checks.
	UAF_API const FProperty* ResolveTargetSubProperty(const UStruct* InVariableStruct, uint8** InOutMemory = nullptr) const;
};
