// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsRead.h"
#include "PlainPropsInternalRead.h"
#include "Misc/Optional.h"

namespace PlainProps
{

static_assert(sizeof(FMemberType) == 1);

//////////////////////////////////////////////////////////////////////////

FLeafRangeView FRangeView::AsLeaves() const
{
	FUnpackedLeafType Leaf = Schema.ItemType.AsLeaf();
	FOptionalEnumSchemaId EnumId = static_cast<FOptionalEnumSchemaId>(Schema.InnermostSchema);
	const uint8* Data = static_cast<const uint8*>(Values.GetData());
	return {Leaf, Schema.Batch, EnumId, NumItems, Data };
}

FStructRangeView FRangeView::AsStructs() const
{
	check(IsStructRange());
	FStructSchemaId Id = static_cast<FStructSchemaId>(Schema.InnermostSchema.Get());
	return {NumItems, Values, {Id, Schema.Batch}};
}

FNestedRangeView FRangeView::AsRanges() const
{
	check(IsNestedRange());
	return {NumItems, Values, Schema};
}

//////////////////////////////////////////////////////////////////////////

FRangeView FNestedRangeIterator::operator*() const 
{
	FByteReader PeekBytes = ByteIt;
	FBitCacheReader PeekBits = BitIt;
	
	FRangeView Out;
	Out.Schema = { Schema.NestedItemTypes[0], Schema.Batch, Schema.InnermostSchema, /* Only valid for nested ranges */ Schema.NestedItemTypes + 1 };
	Out.NumItems = GrabRangeNum(Schema.ItemType.AsRange().MaxSize, /* in-out */ PeekBytes,  /* in-out */ PeekBits);
	Out.Values = GrabRangeValues(Out.NumItems, Schema.NestedItemTypes[0], /* in-out */ PeekBytes);

	return Out;
}

void FNestedRangeIterator::operator++()
{
	uint64 Num = GrabRangeNum(Schema.ItemType.AsRange().MaxSize, /* in-out */ ByteIt, /* in-out */ BitIt);
	(void)GrabRangeValues(Num, Schema.NestedItemTypes[0], /* in-out */ ByteIt);
}

//////////////////////////////////////////////////////////////////////////

const FMemberType*	FMemberReader::GetMemberTypes() const	{ return FStructSchema::GetMemberTypes(Footer); }
const FMemberType*	FMemberReader::GetRangeTypes() const	{ return FStructSchema::GetRangeTypes(Footer, NumMembers); }
const FSchemaId*	FMemberReader::GetInnerSchemas() const	{ return FStructSchema::GetInnerSchemas(Footer, NumMembers, NumRangeTypes, NumMembers - UsesSuper); }
const FMemberId*	FMemberReader::GetMemberNames() const	{ return FStructSchema::GetMemberNames(Footer, NumMembers, NumRangeTypes); }

FMemberReader::FMemberReader(const FStructSchema& Schema, FByteReader Values, FSchemaBatchId InBatch)
: Footer(Schema.Footer)
, Batch(InBatch)
, IsSparse(!Schema.IsDense)
, UsesSuper(PlainProps::UsesSuper(Schema.Inheritance))
, NumMembers(Schema.NumMembers)
, NumRangeTypes(Schema.NumRangeTypes)
, InnerSchemaIdx(SkipDeclaredSuperSchema(Schema.Inheritance))
, ValueIt(Values)
#if DO_CHECK
, NumInnerSchemas(Schema.NumInnerSchemas)
#endif
{
#if DO_CHECK
	check(InnerSchemaIdx <= NumInnerSchemas);
#endif
	checkf(NumRangeTypes != 0xFFFFu, TEXT("GrabRangeTypes() doesn't check for wrap-around"));

	if (IsSparse)
	{
		SkipMissingSparseMembers();
	}
}

FOptionalMemberId FMemberReader::PeekName() const
{
	int32 MemberNameIdx = MemberIdx - UsesSuper;
	return MemberNameIdx >= 0 ? ToOptional(GetMemberNames()[MemberNameIdx]) : NoId;
}

FMemberId FMemberReader::PeekNameUnchecked() const
{
	int32 MemberNameIdx = MemberIdx - UsesSuper;
	return GetMemberNames()[MemberNameIdx];
}

EMemberKind FMemberReader::PeekKind() const
{
	return PeekType().GetKind();
}

FMemberType	FMemberReader::PeekType() const
{
	check(HasMore());
	return GetMemberTypes()[MemberIdx];
}

void FMemberReader::AdvanceToNextMember()
{
	++MemberIdx;
	if (IsSparse)
	{
		SkipMissingSparseMembers();
	}
}

void FMemberReader::SkipMissingSparseMembers()
{
	// Change code in LoadMembers() too
	while (MemberIdx < NumMembers && GrabBit())
	{
		FMemberType Type = GetMemberTypes()[MemberIdx];
		FMemberType InnermostType = Type.IsRange() ? /* advances RangeTypeIdx */ GrabRangeTypes().Last() : Type;
		SkipSchema(InnermostType);
		++MemberIdx;
	}
}

inline void FMemberReader::SkipSchema(FMemberType InnermostType)
{
	if (InnermostType.IsStruct())
	{
		InnerSchemaIdx += !InnermostType.AsStruct().IsDynamic;
	}
	else
	{
		InnerSchemaIdx += InnermostType.AsLeaf().Type == ELeafType::Enum;
	}

#if DO_CHECK
	check(InnerSchemaIdx <= NumInnerSchemas);
#endif
}

FSchemaId FMemberReader::GrabInnerSchema()
{
#if DO_CHECK
	check(InnerSchemaIdx < NumInnerSchemas);
#endif
	uint32 Idx = InnerSchemaIdx++;
	return GetInnerSchemas()[Idx];
}

FStructSchemaId FMemberReader::GrabStructSchema(FStructType Type)
{
	return Type.IsDynamic	? FStructSchemaId { ValueIt.Grab<uint32>() }
							: static_cast<FStructSchemaId&&>(GrabInnerSchema());
}

FOptionalSchemaId FMemberReader::GrabRangeSchema(FMemberType InnermostType)
{
	if (InnermostType.IsStruct())
	{
		return FOptionalSchemaId(GrabStructSchema(InnermostType.AsStruct()));
	}

	ELeafType Type = InnermostType.AsLeaf().Type;
	return Type == ELeafType::Enum ? FOptionalSchemaId(GrabEnumSchema()) : NoId;
}

FLeafView FMemberReader::GrabLeaf()
{
	FLeafView Out = { PeekType().AsLeaf(), Batch };
	Out.Enum = Out.Leaf.Type == ELeafType::Enum ? GrabEnumSchema() : FEnumSchemaId{};
	
	if (Out.Leaf.Type == ELeafType::Bool)
	{
		Out.Value.bValue = GrabBit();
	}
	else
	{
		Out.Value.Ptr = ValueIt.GrabBytes(SizeOf(Out.Leaf.Width));
	}

	AdvanceToNextMember();

	return Out;
}

FStructView FMemberReader::GrabStruct()
{
	check(HasMore());
	FStructType Type = PeekType().AsStruct();
	FStructSchemaId Struct = Type.IsDynamic ? FStructSchemaId{ ValueIt.Grab<uint32>() } : GrabStructSchema(Type);
	FMemoryView Values = ValueIt.GrabSkippableSlice();

	AdvanceToNextMember();

	return { { Struct, Batch }, FByteReader(Values) };
}

TConstArrayView<FMemberType> FMemberReader::GrabRangeTypes()
{
	return GrabInnerRangeTypes(MakeArrayView(GetRangeTypes(), NumRangeTypes), /* in-out */ RangeTypeIdx);
}

FRangeView FMemberReader::GrabRange()
{
	check(HasMore());

	FMemberTypeRange RangeTypes = GrabRangeTypes();
	FRangeView Out;
	Out.Schema.Batch = Batch;
	Out.Schema.InnermostSchema = GrabRangeSchema(RangeTypes.Last());									// #1
	Out.Schema.ItemType = RangeTypes[0];
	Out.Schema.NestedItemTypes = RangeTypes.Num() > 1 ? &RangeTypes[1] : nullptr;
	Out.NumItems = GrabRangeNum(PeekType().AsRange().MaxSize, /* in-out */ ValueIt, /* in-out */ Bits); // #2
	Out.Values = GrabRangeValues(Out.NumItems, Out.Schema.ItemType, /* in-out */ ValueIt);				// #3
	
	AdvanceToNextMember();

	return Out;
}

//FAnyMemberView FMemberReader::GrabAnyMember()
//{
//	FMemberValue Value = GetValueAndAdvance(Type, /* in-out */ ValueIt);
//	
//	return {Type, Id, BatchId, Value};
//}

void FMemberReader::SkipMember()
{
	switch (PeekKind())
	{
		case EMemberKind::Leaf:		(void)GrabLeaf();		break;
		case EMemberKind::Struct:	(void)GrabStruct();		break;
		case EMemberKind::Range:	(void)GrabRange();		break;
	}
}

void FMemberReader::GrabLeaves(void* Out, uint32 Num, SIZE_T Size)
{
	checkSlow(Num);
	check(MemberIdx + Num <= NumMembers);
	const FMemberType* Types = GetMemberTypes() + MemberIdx;
	FLeafType Leaf = Types[0].AsLeaf();
	checkSlow(Leaf.Type != ELeafType::Enum);
	checkSlow(SizeOf(Leaf.Width) == Size);
	for (FMemberType Type : MakeArrayView(Types + 1, Num - 1))
	{
		check(Type == Types[0]);
	}

	
	if (IsSparse)
	{
		uint8* OutIt = static_cast<uint8*>(Out);
		for (uint8* OutLast = OutIt + Num * Size - Size; OutIt != OutLast; OutIt += Size)
		{
			FMemory::Memcpy(OutIt, ValueIt.GrabBytes(Size), Size);
			bool bSkip = GrabBit();
			check(!bSkip);
		}

		FMemory::Memcpy(OutIt, ValueIt.GrabBytes(Size), Size);
		
		MemberIdx += Num;
		SkipMissingSparseMembers();
	}
	else
	{
		const SIZE_T NumBytes = Num * Size;
		FMemory::Memcpy(Out, ValueIt.GrabBytes(NumBytes), NumBytes);
		MemberIdx += Num;
	}
}

//////////////////////////////////////////////////////////////////////////

static TOptional<FStructView> TryGrabSuper(FMemberReader& Members)
{
	if (Members.HasMore() && IsSuper(Members.PeekType()))
	{
		return Members.GrabStruct();
	}

	return NullOpt;
}

FFlatMemberReader::FReader::FReader(FStructView Struct)
: FMemberReader(Struct)
, Owner(Struct.Schema.Resolve().Type)
{}


FFlatMemberReader::FFlatMemberReader(FStructView Struct)
{
	Lineage.Emplace(Struct);
	while (TOptional<FStructView> Super = TryGrabSuper(Lineage.Last()))
	{
		Lineage.Emplace(*Super);
	}
	It = &Lineage.Last();
}

} // namespace PlainProps
