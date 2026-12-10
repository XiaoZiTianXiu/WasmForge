// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsTypes.h"

namespace PlainProps
{

struct FStructSchema;

//////////////////////////////////////////////////////////////////////////

// Serialized schema id of a runtime FInnerId
struct FSchemaId
{
	uint32 Idx = ~0u;
	
	bool operator==(FSchemaId O) const { return Idx == O.Idx; }
	friend uint32 GetTypeHash(FSchemaId Schema) { return GetTypeHash(Schema.Idx); };
};

// Serialized struct id of a runtime FStructId
struct FStructSchemaId : FSchemaId {};
static void KeepDebugInfo(FStructSchemaId*) {};

// Serialized enum id of a runtime FEnumId
struct FEnumSchemaId : FSchemaId {};
static void KeepDebugInfo(FEnumSchemaId*) {};

using FOptionalSchemaId = TOptionalId<FSchemaId>;
using FOptionalStructSchemaId = TOptionalId<FStructSchemaId>;
using FOptionalEnumSchemaId = TOptionalId<FEnumSchemaId>;

inline FOptionalSchemaId		ToOptionalSchema(FOptionalStructSchemaId In)	{ return static_cast<const FOptionalSchemaId&>(static_cast<const FOptionalId&>(In)); }
inline FOptionalSchemaId		ToOptionalSchema(FOptionalEnumSchemaId In)		{ return static_cast<const FOptionalSchemaId&>(static_cast<const FOptionalId&>(In)); }
inline FOptionalEnumSchemaId	ToOptionalEnum(FOptionalSchemaId In)			{ return static_cast<const FOptionalEnumSchemaId&>(static_cast<const FOptionalId&>(In)); }
inline FOptionalStructSchemaId	ToOptionalStruct(FOptionalSchemaId In)			{ return static_cast<const FOptionalStructSchemaId&>(static_cast<const FOptionalId&>(In)); }

//////////////////////////////////////////////////////////////////////////

// Represents a batch currently being read from
class FSchemaBatchId
{
	friend class FReadSchemaRegistry;
	uint16 Idx = 0;
};

// Represents a struct schema in a currently mounted batch
struct FStructSchemaHandle
{
	FStructSchemaId			Id;
	FSchemaBatchId			Batch;

	PLAINPROPS_API const FStructSchema&	Resolve() const;
};

// Represents a dynamic struct or a struct schema in a currently mounted batch.
// Use with care, code using FStructSchemaHandle is more performant and easier to maintain.
struct FOptionalStructSchemaHandle
{
	FOptionalStructSchemaId	Id;
	FSchemaBatchId			Batch;

	PLAINPROPS_API const FStructSchema&	Resolve() const; // @pre bool()

	explicit operator bool() const { return !!Id; }
};

struct FLeafSchema
{
	FUnpackedLeafType		Leaf;
	FSchemaBatchId			Batch;
	FOptionalEnumSchemaId	Enum;
};

struct FRangeSchema
{
	FMemberType				ItemType;
	FSchemaBatchId			Batch;				// Needed to resolve inner schema
	FOptionalSchemaId		InnermostSchema;
	const FMemberType*		NestedItemTypes;	// For nested ranges, can be out-of-bounds otherwise
};

} // namespace PlainProps
