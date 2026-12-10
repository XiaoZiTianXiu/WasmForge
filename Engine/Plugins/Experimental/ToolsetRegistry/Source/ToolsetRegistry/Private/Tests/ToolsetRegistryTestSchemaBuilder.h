// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "JsonDomBuilder.h"

#include "ToolsetRegistry/ToolAccessMode.h"

/// Utility functions for generating toolset JSON schemas.

// Call this first to create a base toolset schema object with the toolset's name, version, and description.
// Call AsJsonObject on it when you are done to generate a TSharedRef<FJsonObject> from it.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeSchemaBuilder(
	const FString& Name, const FString& Version, const FString& Description);

// Add a tool schema to the tools array and add the tools array to the schema builder.  Returns the tools
// array if you want to add more tool entries to it.
TOOLSETREGISTRY_API FJsonDomBuilder::FArray AddToolSchema(
	FJsonDomBuilder::FObject& Builder, FJsonDomBuilder::FArray& ToolsArray,
	FJsonDomBuilder::FObject& ToolEntry);

// Make a tool schema with the tool's name and description, input schema, output schema, and an
// annotations object holding the access mode.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeToolSchemaEntry(
	const FString& Name, const FString& Description,
	FJsonDomBuilder::FObject& InputSchema, FJsonDomBuilder::FObject& OutputSchema,
	EToolAccessMode AccessMode = EToolAccessMode::Execute);

// Add the annotations object carrying the tool's access mode to a tool schema entry.  The baker
// emits it after the input and output schemas, so add it last to keep serialized key order
// matching for tests that compare schema strings.
TOOLSETREGISTRY_API void AddAccessModeToToolSchemaEntry(
	FJsonDomBuilder::FObject& ToolSchema, EToolAccessMode AccessMode = EToolAccessMode::Execute);

// Add the flag after properties and required fields to match the baker's serialized key order.
// MakeToolSchemaEntry calls CloseInputSchema and modifies the caller's InputSchema.
TOOLSETREGISTRY_API void CloseInputSchema(FJsonDomBuilder::FObject& InputSchema);

// Make a schema object that you can use for either an input or output schema.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeSchema();

// Make a property object for putting in an input or output schema, specifying its type and an optional
// default value.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeProperty(
	const FString& Type, TSharedPtr<FJsonValue> DefaultValue = nullptr);

// Make an array property object for putting in an input or output schema, specifying the type of its items.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeArrayProperty(const FString& Type);

// Make a set property object for putting in an input or output schema, specifying the type of its items.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeSetProperty(const FString& Type);

// Make a map property object for putting in an input or output schema, specifying the type of its items.
TOOLSETREGISTRY_API FJsonDomBuilder::FObject MakeMapProperty(const FString& Type);

// Make a property object for putting in an input or output schema, specifying its name, type and an optional
// default value.
FJsonDomBuilder::FObject MakeNamedProperty(
	const FString& Name, const FString& Type, TSharedPtr<FJsonValue> DefaultValue = nullptr);

// Add a property object to an input or output schema.
TOOLSETREGISTRY_API void AddPropertiesToSchema(FJsonDomBuilder::FObject& Schema, FJsonDomBuilder::FObject Properties);

// Add a required list of names to an input or output schema.
TOOLSETREGISTRY_API void AddRequiredListToSchema(FJsonDomBuilder::FObject& Schema, const TArray<FString>& RequiredList);

