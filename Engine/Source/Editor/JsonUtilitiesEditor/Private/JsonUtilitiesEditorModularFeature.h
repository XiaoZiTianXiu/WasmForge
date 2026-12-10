// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "JsonUtilitiesModularFeature.h"

/**
 * Derived class for Modular Feature - Editor functionality that the Runtime module will call when in Editor, to collect metadata.
 * Registered in Editor module.
 */
class FJsonUtilitiesEditorModularFeature : public IJsonUtilitiesModularFeature
{
public:

	JSONUTILITIESEDITOR_API virtual FJsonSchemaEditorMetadata FPropertyToJsonSchemaMetadata(TNotNull<const FProperty*> Property,
		const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory) const override;

	JSONUTILITIESEDITOR_API virtual	FJsonSchemaEditorMetadata UStructToJsonSchemaMetadata(TNotNull<const UStruct*>,
		const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory) const override;
};
