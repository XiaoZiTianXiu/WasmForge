// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Features/IModularFeatures.h"

#include "JsonSchema/JsonSchemaPropertyFilter.h"
#include "JsonSchema/JsonSchemaEditorMetadata.h"

/**
 * Base class for Modular Feature - Editor functionality that the Runtime module will call when in Editor, to collect metadata.
 * See Editor module for derivation and registration.
 */
class IJsonUtilitiesModularFeature : public IModularFeature
{
public:
	
	JSONUTILITIES_API static const FName Name;

	JSONUTILITIES_API IJsonUtilitiesModularFeature();
	virtual ~IJsonUtilitiesModularFeature() = default;
	
	JSONUTILITIES_API static IJsonUtilitiesModularFeature* Get();

	
	virtual FJsonSchemaEditorMetadata FPropertyToJsonSchemaMetadata(TNotNull<const FProperty*> Property,
		const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory) const = 0;

	virtual FJsonSchemaEditorMetadata UStructToJsonSchemaMetadata(TNotNull<const UStruct*> Struct,
		const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory) const = 0;
};
