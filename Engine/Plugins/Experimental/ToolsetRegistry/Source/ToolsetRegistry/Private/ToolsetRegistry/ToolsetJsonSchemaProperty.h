// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectMacros.h"
#include "UObject/StructOpsTypeTraits.h"

#include "ToolsetRegistry/ToolsetJsonSchema.h"

#include "ToolsetJsonSchemaProperty.generated.h"

class FArchive;
class FOutputDevice;
class UObject;

/**
 * A toolset schema held by a UPROPERTY.
 *
 * The parsed schema is the only representation callers see: reads go through Get, writes through
 * Set, and text exists only for the duration of a Serialize or an ExportTextItem. Serialising in
 * both directions from the schema itself is what keeps that true - there is no stored string for
 * an edit to drift from, and no save path that can forget to refresh one.
 *
 * Copies share one schema, as FToolsetJsonSchema does. Publish a change by Set-ing a rebuilt
 * schema rather than mutating the object a copy handed out, or every copy sees the edit.
 */
USTRUCT()
struct FToolsetJsonSchemaProperty
{
	GENERATED_BODY()

	FToolsetJsonSchemaProperty() = default;

	explicit FToolsetJsonSchemaProperty(UE::ToolsetRegistry::FToolsetJsonSchema InSchema) :
		Schema(MoveTemp(InSchema))
	{
	}

	const UE::ToolsetRegistry::FToolsetJsonSchema& Get() const
	{
		return Schema;
	}

	void Set(UE::ToolsetRegistry::FToolsetJsonSchema InSchema)
	{
		Schema = MoveTemp(InSchema);
	}

	bool IsEmpty() const
	{
		return Schema.IsEmpty();
	}

	/** Compares parsed content, independent of object identity and JSON object key order. */
	TOOLSETREGISTRY_API bool operator==(const FToolsetJsonSchemaProperty& Other) const;

	TOOLSETREGISTRY_API bool Serialize(FArchive& Ar);

	TOOLSETREGISTRY_API bool ExportTextItem(FString& ValueStr,
		const FToolsetJsonSchemaProperty& DefaultValue, UObject* Parent, int32 PortFlags,
		UObject* ExportRootScope) const;

	TOOLSETREGISTRY_API bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent,
		FOutputDevice* ErrorText);

private:
	UE::ToolsetRegistry::FToolsetJsonSchema Schema;
};

template<>
struct TStructOpsTypeTraits<FToolsetJsonSchemaProperty>
	: public TStructOpsTypeTraitsBase2<FToolsetJsonSchemaProperty>
{
	enum
	{
		WithIdenticalViaEquality = true,
		WithSerializer = true,
		WithExportTextItem = true,
		WithImportTextItem = true,
	};
};
