// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsSchemaTypes.h"

namespace PlainProps
{

// Todo: Rename FAnyMemberSchema to FMemberSchema, see FMemberSchema in Build.h.
struct FAnyMemberSchema
{
	using FMemberTypeRange = TConstArrayView<FMemberType>;

	FMemberType				Type;
	FSchemaBatchId			Batch;
	FOptionalSchemaId		InnerSchema;
	FMemberTypeRange		InnerRangeTypes;

	FMemberType GetInnermostType() const
	{
		return InnerRangeTypes.Num() > 0 ? InnerRangeTypes.Last() : Type;
	}
};

inline FRangeSchema ToRangeSchema(const FAnyMemberSchema& Any)
{
	check(Any.Type.IsRange());
	return { Any.InnerRangeTypes[0], Any.Batch, Any.InnerSchema, Any.InnerRangeTypes.Num() > 1 ? &Any.InnerRangeTypes[1] : nullptr };
}

// Iterates over struct schema structure (types and names) without reading values
class FSchemaVisitor
{
public:
	PLAINPROPS_API FSchemaVisitor(FStructSchemaHandle Schema);
	FSchemaVisitor(const FStructSchema& Schema, FSchemaBatchId InBatch);

	FType					GetStruct() const		{ return Struct; }
	bool					IsDense() const			{ return bIsDense; }
	uint16					GetVersion() const		{ return Version; }

	bool					HasMore() const			{ return MemberIdx < NumMembers; }
	bool					HasSuper() const		{ return bUsesSuper && MemberIdx == 0; }		

	PLAINPROPS_API FOptionalMemberId			PeekName() const;		// @pre HasMore()
	PLAINPROPS_API EMemberKind					PeekKind() const;		// @pre HasMore()
	PLAINPROPS_API FMemberType					PeekType() const;		// @pre HasMore()

	PLAINPROPS_API FOptionalStructSchemaHandle	GetDeclSuper() const;
	PLAINPROPS_API FAnyMemberSchema				GrabMember();			// @pre HasMore()
	PLAINPROPS_API FLeafSchema					GrabLeaf();				// @pre PeekKind() == EMemberKind::Leaf
	PLAINPROPS_API FOptionalStructSchemaHandle	GrabStruct();			// @pre PeekKind() == EMemberKind::Struct
	PLAINPROPS_API FRangeSchema					GrabRange();			// @pre PeekKind() == EMemberKind::Range

private:
	const FMemberType*		Footer;
	const FSchemaBatchId	Batch;
	const FType				Struct;
	const bool				bIsDense : 1;
	const bool				bHasSuper : 1;
	const bool				bUsesSuper : 1;
	const uint16			Version;
	const uint32			NumMembers;
	const uint32			NumRangeTypes;
	const uint32			NumInnerSchemas;

	uint32					MemberIdx = 0;
	uint32					RangeTypeIdx = 0;
	uint32					InnerSchemaIdx = 0;

	void					AdvanceToNextMember()	{ ++MemberIdx; }

	using FMemberTypeRange = TConstArrayView<FMemberType>;

	FMemberTypeRange		GrabRangeTypes();
	FSchemaId				GrabInnerSchema();
	FOptionalEnumSchemaId	GrabLeafSchema(FLeafType Leaf);
	FOptionalStructSchemaId	GrabStructSchema(FStructType Struct);
	FOptionalSchemaId		GrabRangeSchema(FMemberType InnermostType);

	const FMemberType*		GetMemberTypes() const;
	const FMemberType*		GetRangeTypes() const;
	const FSchemaId*		GetInnerSchemas() const;
	const FMemberId*		GetMemberNames() const;
};

} // namespace PlainProps
