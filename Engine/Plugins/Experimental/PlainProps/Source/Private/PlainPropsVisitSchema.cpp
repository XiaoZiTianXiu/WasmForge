// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsVisitSchema.h"
#include "PlainPropsInternalFormat.h"
#include "PlainPropsInternalRead.h" // TODO: only for GrabInnerRangeTypes, should be moved to a slim util header

namespace PlainProps
{

FSchemaVisitor::FSchemaVisitor(FStructSchemaHandle Schema) : FSchemaVisitor(Schema.Resolve(), Schema.Batch) { }

FSchemaVisitor::FSchemaVisitor(const FStructSchema& Schema, FSchemaBatchId InBatch)
: Footer(Schema.Footer)
, Batch(InBatch)
, Struct(Schema.Type)
, bIsDense(Schema.IsDense)
, bHasSuper(Schema.Inheritance != ESuper::No)
, bUsesSuper(UsesSuper(Schema.Inheritance))
, Version(Schema.Version)
, NumMembers(Schema.NumMembers)
, NumRangeTypes(Schema.NumRangeTypes)
, NumInnerSchemas(Schema.NumInnerSchemas)
, InnerSchemaIdx(SkipDeclaredSuperSchema(Schema.Inheritance))
{
	check(InnerSchemaIdx <= NumInnerSchemas);
	checkf(NumRangeTypes != 0xFFFFu, TEXT("GrabRangeTypes() doesn't check for wrap-around"));
}

FOptionalMemberId FSchemaVisitor::PeekName() const
{
	int32 MemberNameIdx = MemberIdx - bUsesSuper;
	return MemberNameIdx >= 0 ? ToOptional(GetMemberNames()[MemberNameIdx]) : NoId;
}

EMemberKind FSchemaVisitor::PeekKind() const
{
	return PeekType().GetKind();
}

FMemberType	FSchemaVisitor::PeekType() const
{
	check(HasMore());
	return GetMemberTypes()[MemberIdx];
}

FOptionalStructSchemaHandle FSchemaVisitor::GetDeclSuper() const
{
	if (bHasSuper)
	{
		check(NumInnerSchemas > 0);
		return { static_cast<FStructSchemaId>(GetInnerSchemas()[0]), Batch };
	}
	return { NoId, Batch };
}

FAnyMemberSchema FSchemaVisitor::GrabMember()
{
	check(HasMore());
	FMemberType Type = PeekType();
	FAnyMemberSchema Out{ Type, Batch };

	switch (PeekKind())
	{
		case EMemberKind::Leaf:
			Out.InnerSchema = ToOptionalSchema(GrabLeafSchema(Type.AsLeaf()));
			break;
		case EMemberKind::Struct:
			Out.InnerSchema = ToOptionalSchema(GrabStructSchema(Type.AsStruct()));
			break;
		case EMemberKind::Range:
			Out.InnerRangeTypes = GrabRangeTypes();
			Out.InnerSchema = GrabRangeSchema(Out.GetInnermostType());
			break;
	}

	AdvanceToNextMember();
	return Out;
}

FLeafSchema FSchemaVisitor::GrabLeaf()
{
	FLeafType Leaf = PeekType().AsLeaf();
	FOptionalEnumSchemaId Enum = GrabLeafSchema(Leaf);
	AdvanceToNextMember();
	return { Leaf, Batch, Enum };
}

FOptionalStructSchemaHandle FSchemaVisitor::GrabStruct()
{
	FStructType StructType = PeekType().AsStruct();
	FOptionalStructSchemaId StructId = GrabStructSchema(StructType);
	AdvanceToNextMember();
	return { StructId, Batch };
}

FRangeSchema FSchemaVisitor::GrabRange()
{
	FMemberTypeRange RangeTypes = GrabRangeTypes();
	FMemberType InnermostType = RangeTypes.Last();
	FOptionalSchemaId Inner = GrabRangeSchema(InnermostType);
	AdvanceToNextMember();
	return { RangeTypes[0], Batch, Inner, RangeTypes.Num() > 1 ? &RangeTypes[1] : nullptr };
}

FSchemaVisitor::FMemberTypeRange FSchemaVisitor::GrabRangeTypes()
{
	return GrabInnerRangeTypes(MakeArrayView(GetRangeTypes(), NumRangeTypes), /* in-out */ RangeTypeIdx);
}

FSchemaId FSchemaVisitor::GrabInnerSchema()
{
	check(InnerSchemaIdx < NumInnerSchemas);
	uint32 Idx = InnerSchemaIdx++;
	return GetInnerSchemas()[Idx];
}

FOptionalEnumSchemaId FSchemaVisitor::GrabLeafSchema(FLeafType Member)
{
	return Member.Type == ELeafType::Enum ? ToOptional(FEnumSchemaId(GrabInnerSchema())) : NoId;
}

FOptionalStructSchemaId FSchemaVisitor::GrabStructSchema(FStructType Member)
{
	return Member.IsDynamic ? NoId : ToOptional(FStructSchemaId(GrabInnerSchema()));
}

FOptionalSchemaId FSchemaVisitor::GrabRangeSchema(FMemberType InnermostType)
{
	check(!InnermostType.IsRange());
	return InnermostType.IsStruct() ?
		ToOptionalSchema(GrabStructSchema(InnermostType.AsStruct())) :
		ToOptionalSchema(GrabLeafSchema(InnermostType.AsLeaf()));
}

const FMemberType* FSchemaVisitor::GetMemberTypes() const
{
	return FStructSchema::GetMemberTypes(Footer);
}

const FMemberType* FSchemaVisitor::GetRangeTypes() const
{
	return FStructSchema::GetRangeTypes(Footer, NumMembers);
}

const FSchemaId* FSchemaVisitor::GetInnerSchemas() const
{
	return FStructSchema::GetInnerSchemas(Footer, NumMembers, NumRangeTypes, NumMembers - bUsesSuper);
}

const FMemberId* FSchemaVisitor::GetMemberNames() const
{
	return FStructSchema::GetMemberNames(Footer, NumMembers, NumRangeTypes);
}

} // namespace PlainProps
