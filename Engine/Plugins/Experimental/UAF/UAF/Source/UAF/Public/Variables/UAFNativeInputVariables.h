// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Class.h"
#include "UObject/ObjectMacros.h"
#include "UAFNativeInputVariables.generated.h"

/**
 * Base for native shared variable structs whose members are all Input variables. Derive from it to declare the scope;
 * structs that don't stay Internal. Input members live in the input variable context: gameplay writes them with
 * UUAFComponent::SetVariable, UAF only reads them. Split a struct in two when some members are written by UAF.
 */
USTRUCT()
struct FUAFNativeInputVariablesBase
{
	GENERATED_BODY()
};

namespace UE::UAF
{

// Whether a native shared variable struct holds Input variables
inline bool IsNativeInputVariablesStruct(const UScriptStruct* InStruct)
{
	return InStruct != nullptr && InStruct->IsChildOf(FUAFNativeInputVariablesBase::StaticStruct());
}

}
