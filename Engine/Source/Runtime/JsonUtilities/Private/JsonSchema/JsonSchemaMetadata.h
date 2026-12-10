// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"

#include "JsonSchema/JsonSchemaPropertyFilter.h"

class FProperty;
class UStruct;
class UFunction;
class UScriptStruct;
class FStructOnScope;

namespace UE::JsonSchema::Metadata
{
	/** bEnclosingDefaultOverridesStruct omits the default of a struct member whose struct's default is overridden by an enclosing struct. */
	JSONUTILITIES_API TSharedRef<FJsonObject> GetPropertyMetadata(TNotNull<const FProperty*> Property, const FJsonSchemaPropertyFilter& PropertyFilter, bool bEnclosingDefaultOverridesStruct = false);
	JSONUTILITIES_API TSharedRef<FJsonObject> GetStructMetadata(TNotNull<const UStruct*> Struct);

	/**
	 * True for a string, name, text, UTF-8 string or Verse string property, or a Verse path, which JSON all reads and
	 * writes as a string. Shared by the generator's type dispatch and the metadata enrichment so both agree on what is text.
	 */
	bool IsStringLikeProperty(TNotNull<const FProperty*> Property);

	/** Constructs a default instance of Struct, or returns null if that isn't possible. */
	TSharedPtr<FStructOnScope> MakeDefaultStructInstance(const UScriptStruct* Struct);

	/**
	 * Whether a struct's default for Member holds nested structs that differ from those structs' own defaults.
	 * Importing JSON leaves what it omits at the destination's value, so a default-constructed destination
	 * gives the nested structs' members the enclosing struct's values, not their own defaults.
	 * Pass the owner's default instance memory if the caller has one.
	 */
	JSONUTILITIES_API bool HasOverriddenNestedStructDefaults(const FProperty* Member, const void* OwnerDefaultMemory = nullptr);
}
