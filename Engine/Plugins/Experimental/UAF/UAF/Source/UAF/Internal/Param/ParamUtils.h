// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FAnimNextParamType;
struct FUniversalObjectLocator;
#if WITH_EDITOR
class URigVMController;
struct FPropertyBagPropertyDesc;
struct FRigVMPinInfoArray;
#endif

namespace UE::UAF
{

struct FParamCompatibility;

struct FParamUtils
{
	// Check to see if a parameter handle is compatible with another. The order of the parameters
	// imply directionality, e.g. IsCompatible((int64)InLHS, (int32)InRHS) is allowed as no data loss 
	// occurs, but IsCompatible((int32)InLHS, (int64)InRHS) is not as B could be truncated.
	static UAF_API FParamCompatibility GetCompatibility(const FAnimNextParamType& InLHS, const FAnimNextParamType& InRHS);

	// Check whether the supplied function can be used to access/map parameters. Does not check type for validity.
	// @param	InFunction	The function to check
	// @param	InClass		The expected class to check - used to determine if hoisted functions are valid in this context.
	static UAF_API bool CanUseFunction(const UFunction* InFunction, const UClass* InExpectedClass);

	// Check whether the supplied function can be used to access/map parameters. Checks type and returns it in OutType
	// @param	InFunction		The function to check
	// @param	InClass			The expected class to check - used to determine if hoisted functions are valid in this context.
	// @param	OutType			Type of the function's return value
	static UAF_API bool CanUseFunction(const UFunction* InFunction, const UClass* InExpectedClass, FAnimNextParamType& OutType);
	
	// Check (via flags only) the supplied property can be used to access/map parameters
	static UAF_API bool CanUseProperty(const FProperty* InProperty);

	// Check whether the supplied property can be used to access/map parameters. Checks type and returns it in OutType
	static UAF_API bool CanUseProperty(const FProperty* InProperty, FAnimNextParamType& OutType);

	// Convert a UOL to an FName
	static UAF_API FName LocatorToName(const FUniversalObjectLocator& InLocator);

#if WITH_EDITOR
	// Emits one Output pin per desc as sub-pins of the trait pin at InParentPinIndex, so consumer wires resolve to them.
	// Shared by the traits that expose a list of typed parameters as programmatic pins (event parameters, notify parameters).
	static UAF_API void AddOutputPinsFromDescs(TConstArrayView<FPropertyBagPropertyDesc> InDescs, URigVMController* InController, int32 InParentPinIndex, FRigVMPinInfoArray& OutPinArray);
#endif
};

}