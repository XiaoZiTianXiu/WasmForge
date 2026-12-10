// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Variant.h"

class UScriptStruct;

/**
 * Moves core struct values (e.g. FIntPoint, FVector, FGuid) in and out of an FVariant through their reflected
 * struct, for code that handles variant values generically, such as script and JSON conversion.
 */
namespace UE::Variant
{
	/** @return The reflected struct that a variant of InType holds, or null if InType is not a core struct type. */
	COREUOBJECT_API const UScriptStruct* GetStructForType(EVariantTypes InType);

	/** @return The variant type that holds a value of InStruct, or Empty if a variant cannot hold one. */
	COREUOBJECT_API EVariantTypes GetTypeForStruct(const UScriptStruct* InStruct);

	/**
	 * Copies the core struct value that InVariant holds into OutStruct, an initialized instance of GetStructForType(InVariant.GetType()).
	 * @return false if InVariant does not hold a core struct value.
	 */
	COREUOBJECT_API bool GetStructValue(const FVariant& InVariant, void* OutStruct);

	/**
	 * Stores a copy of InStruct, an instance of InStructType, in OutVariant.
	 * @return false, leaving OutVariant unchanged, if a variant cannot hold a value of InStructType.
	 */
	COREUOBJECT_API bool SetStructValue(FVariant& OutVariant, const UScriptStruct* InStructType, const void* InStruct);
}
