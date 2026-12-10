// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsSave.h"
#include "PlainPropsBind.h"
#include "PlainPropsInternalBind.h"
#include "PlainPropsInternalBuild.h"
#include "PlainPropsInternalDiff.h"
#include "PlainPropsInternalFormat.h"
#include "PlainPropsSaveMember.h"
#include "Algo/Find.h"
#include <type_traits>

namespace PlainProps
{

FBaseline::FBaseline(FDefaultLink* Chain UE_LIFETIMEBOUND, int32 Num)
: Ptr(reinterpret_cast<uint64>(Chain) | TagBit)
{
	check(Num >= 2);
	for (FDefaultLink& Link : MakeArrayView(Chain, Num))
	{
		checkSlow(!(Link.Ptr & TagBit));
	}

	// Tag last link
	Chain[Num - 1].Ptr |= TagBit;
}

static uint64 GetBit(uint8 Byte, uint8 BitIdx)
{
	return (Byte >> BitIdx) & 1;
}

static uint64 SaveLeaf(const uint8* Member, FUnpackedLeafBindType Leaf)
{
#if DO_CHECK
	if (Leaf.Type == ELeafBindType::Float)
	{
		switch (Leaf.Width)
		{
			case ELeafWidth::B32: return ValueCast(*reinterpret_cast<const float*>(Member));
			case ELeafWidth::B64: return ValueCast(*reinterpret_cast<const double*>(Member));
			default: check(false); return 0;
		}

	}
#endif

	if (Leaf.Type == ELeafBindType::BitfieldBool)
	{
		return GetBit(*Member, Leaf.BitfieldIdx);
	}
	else
	{
		// Undefined behavior. If problematic, use memcpy or switch(Leaf.Type) and ValueCast(reinterpret_cast<...>(Member))  
		switch (Leaf.Width)
		{
			case ELeafWidth::B8:	return *Member;
			case ELeafWidth::B16:	return *reinterpret_cast<const uint16*>(Member);
			case ELeafWidth::B32:	return *reinterpret_cast<const uint32*>(Member);
			case ELeafWidth::B64:	return *reinterpret_cast<const uint64*>(Member);
		}
	}
	check(false);
	return uint64(0);
}

struct FLeafRangeSaver
{
	FBuiltRange* Out;
	uint8* OutIt;
	uint8* OutEnd;

	FLeafRangeSaver(FScratchAllocator& Scratch, uint64 Num, SIZE_T LeafSize)
	: Out(FBuiltRange::Create(Scratch, Num, LeafSize))
	, OutIt(Out->Data)
	, OutEnd(OutIt + Num * LeafSize)
	{}

	void Append(FExistingItemSlice Slice, uint32 Stride, SIZE_T LeafSize, const FSaveContext&)
	{
		check(OutIt + Slice.Num * LeafSize <= OutEnd);
		FMemory::Memcpy(OutIt, Slice.Data, Slice.Num * LeafSize);
		OutIt += Slice.Num * LeafSize;
	}

	FBuiltRange* Finish()
	{
		check(OutIt == OutEnd);
		return Out;
	}
};

template<SIZE_T LeafSize>
struct TStridingLeafRangeSaver : FLeafRangeSaver
{
	inline TStridingLeafRangeSaver(FScratchAllocator& Scratch, uint64 Num, SIZE_T) : FLeafRangeSaver(Scratch, Num, LeafSize) {}

	inline void Append(FExistingItemSlice Slice, uint32 Stride, SIZE_T, const FSaveContext&)
	{
		uint8* Dst = OutIt;
		for (const uint8* Src = static_cast<const uint8*>(Slice.Data), *SrcEnd = Src + Slice.Num * Stride; Src != SrcEnd; Src += Stride, Dst += LeafSize)
		{
			FMemory::Memcpy(Dst, Src, LeafSize);
		}
		OutIt = Dst;
	}

};

//////////////////////////////////////////////////////////////////////////

template<typename BuiltItemType, typename ItemSchemaType>
struct TNonLeafRangeSaver
{
	FBuiltRange* Out;
	BuiltItemType* It;

	TNonLeafRangeSaver(FScratchAllocator& Scratch, uint64 Num, ItemSchemaType)
	: Out(FBuiltRange::Create(Scratch, Num, sizeof(BuiltItemType)))
	, It(reinterpret_cast<BuiltItemType*>(Out->Data))
	{}

	void Append(FExistingItemSlice Slice, uint32 Stride, ItemSchemaType Schema, const FSaveContext& OuterCtx)
	{
		check(It + Slice.Num <= reinterpret_cast<BuiltItemType*>(Out->Data) + Out->Num);
		for (uint64 Idx = 0; Idx < Slice.Num; ++Idx)
		{
			*It++ = SaveRangeItem(Slice.At(Idx, Stride), Schema, OuterCtx);
		}
	}

	[[nodiscard]] FBuiltRange* Finish()
	{
		check(It == reinterpret_cast<BuiltItemType*>(Out->Data) + Out->Num);
		return Out;
	}
};

struct FDefaultStruct
{
	FBindId			Id;
	const void*		Struct;
};

using FInternalNestedRangeSaver = TNonLeafRangeSaver<FBuiltRange*, FRangeMemberBinding>;
using FInternalStructRangeSaver = TNonLeafRangeSaver<FBuiltStruct*, FBindId>;
using FInternalStructRangeDeltaSaver = TNonLeafRangeSaver<FBuiltStruct*, FDefaultStruct>;

//////////////////////////////////////////////////////////////////////////
struct FNoDefaultsContext final : FSaveContext 
{
	static const void* GetDefault(FBindId Id) { return nullptr; }
};

struct FValidDefaultsContext final : FSaveContext 
{
	const void* GetDefault(FBindId Id) const { return Defaults->Find(Id); }
};

//////////////////////////////////////////////////////////////////////////

struct FNoBaseline final : FBaseline
{
	static constexpr bool bValid = false;

	FNoBaseline() : FBaseline(nullptr) {}
};

struct FSuperBaseline final : FBaseline
{
	static constexpr bool bValid = false;

	explicit FSuperBaseline(FBaseline Base) : FBaseline(Base) {}
};

struct FValidBaseline final : FBaseline
{
	// code paths using this are guaranteed to be in a specialization case (FValidBaseline, FSuperBaseline or FNoBaseline)
	static constexpr bool bValid = true;

	explicit FValidBaseline(const void* Default) : FBaseline(Default) {}
	explicit FValidBaseline(FBaseline Base) : FBaseline(Base) {}
};

//////////////////////////////////////////////////////////////////////////

template<typename BaselineType, typename ContextType>
const FStructDeclaration& SaveStructDelta(FMemberBuilder& Out, const void* Struct, BaselineType Base, FBindId Id, const ContextType& Ctx);

template<typename BaselineType, typename ContextType>
FBuiltStruct* SaveStructDelta(const void* Struct, BaselineType Base, FBindId Id, const ContextType& Ctx);

template<typename ContextType>
FBuiltStruct* SaveStructDeltaIfDiff(const void* Struct, FValidBaseline Base, FBindId Id, const ContextType& Ctx);

//////////////////////////////////////////////////////////////////////////

template<typename ContextType>
const FStructDeclaration& SaveSuperStructDelta(FMemberBuilder& Out, const void* Struct, FNoBaseline Base, FBindId SuperId, const ContextType& Ctx)
{
	return SaveStructDelta(Out, Struct, Base, SuperId, Ctx);
}

template<typename BaselineType, typename ContextType>
const FStructDeclaration& SaveSuperStructDelta(FMemberBuilder& Out, const void* Struct, BaselineType Base, FBindId SuperId, const ContextType& Ctx)
{
	FValidBaseline SuperBase = static_cast<FValidBaseline>(Base.Super());
	check(SuperBase.Get());
	return SaveStructDelta(Out, Struct, SuperBase, SuperId, Ctx);
}

//////////////////////////////////////////////////////////////////////////

template<typename BaselineType, typename ContextType>
void SaveCustom(ICustomBinding* Custom, FMemberBuilder& Out, const void* Struct, BaselineType Base, FBindId Id, const ContextType& Ctx)
{
	if constexpr (BaselineType::bValid)
	{
		if (Custom->DiffCustom(Struct, Base.Get(), Ctx))
		{
			Custom->SaveCustom(Out, Struct, Base, Ctx);
		}
	}
	else if (const void* Default = Ctx.GetDefault(Id))
	{
		if (Custom->DiffCustom(Struct, Default, Ctx))
		{
			Custom->SaveCustom(Out, Struct, FValidBaseline(Default), Ctx);
		}
	}
	else
	{
		Custom->SaveCustom(Out, Struct, FNoBaseline{}, Ctx);
	}
}

//////////////////////////////////////////////////////////////////////////

template<typename ContextType>
void SaveCustomIfDiff(ICustomBinding* Custom, FMemberBuilder& Out, const void* Struct, FValidBaseline Base, FBindId Id, const ContextType& Ctx)
{
	if (Custom->DiffCustom(Struct, Base.Get(), Ctx))
	{
		Custom->SaveCustom(Out, Struct, Base, Ctx);
	}
}

//////////////////////////////////////////////////////////////////////////

template<EMemberPresence Occupancy, typename BaselineType, typename ContextType>
void SaveLeafMember(FMemberBuilder& Out, const void* Struct, BaselineType Base, const void* Default, FMemberId Name, const ContextType& Ctx, FLeafMemberBinding Member)
{
	if constexpr (BaselineType::bValid && Occupancy == EMemberPresence::AllowSparse)
	{
		if (DiffLeaf(At(Struct, Member.Offset), At(Default, Member.Offset), Member.Leaf))
		{
			Out.AddLeaf(Name, ToUnpackedLeafType(Member.Leaf), Member.Enum, SaveLeaf(At(Struct, Member.Offset), Member.Leaf));
		}
	}
	else
	{
		Out.AddLeaf(Name, ToUnpackedLeafType(Member.Leaf), Member.Enum, SaveLeaf(At(Struct, Member.Offset), Member.Leaf));
	}
}

//////////////////////////////////////////////////////////////////////////

static bool DiffItem(const uint8* A, const uint8* B, const FSaveContext& Ctx, FRangeMemberBinding Member);

template<EMemberPresence Occupancy, typename BaselineType, typename ContextType>
void SaveRangeMember(FMemberBuilder& Out, const void* Struct, BaselineType Base, const void* Default, FMemberId Name, const ContextType& Ctx, FRangeMemberBinding Member)
{
	if constexpr (BaselineType::bValid && Occupancy == EMemberPresence::AllowSparse)
	{
		const uint8* Range = At(Struct, Member.Offset);
		if (DiffItem(Range, At(Default, Member.Offset), static_cast<const FSaveContext&>(Ctx), Member))
		{
			Out.AddRange(Name, {CreateRangeSchema(Ctx.Scratch, Member), SaveRange(Range, Member, Ctx)});
		}
	}
	else
	{
		Out.AddRange(Name, { CreateRangeSchema(Ctx.Scratch, Member), SaveRange(At(Struct, Member.Offset), Member, Ctx) });
	}
}

//////////////////////////////////////////////////////////////////////////
template<EMemberPresence Occupancy, typename ContextType>
void SaveStructMember(FMemberBuilder& Out, const void* Struct, FSuperBaseline, const void*, FMemberId Name, const ContextType& Ctx, FStructMemberBinding Member)
{
	SaveStructMember<Occupancy>(Out, Struct, FNoBaseline{}, nullptr, Name, Ctx, Member);
}

template<EMemberPresence Occupancy, typename ContextType>
void SaveStructMember(FMemberBuilder& Out, const void* Struct, FNoBaseline, const void*, FMemberId Name, const ContextType& Ctx, FStructMemberBinding Member)
{
	if (const void* Default = Ctx.GetDefault(Member.Id))
	{
		FValidBaseline MemberBase(Default);
		if constexpr (Occupancy == EMemberPresence::RequireAll)
		{
			Out.AddStruct(Name, Member.Id, SaveStructDelta(At(Struct, Member.Offset), MemberBase, Member.Id, Ctx));
		}
		else
		{
			if (FBuiltStruct* BuiltStruct = SaveStructDeltaIfDiff(At(Struct, Member.Offset), MemberBase, Member.Id, Ctx))
			{
				Out.AddStruct(Name, Member.Id, BuiltStruct);
			}
		}
	}
	else
	{
		Out.AddStruct(Name, Member.Id, SaveStructDelta(At(Struct, Member.Offset), FNoBaseline{}, Member.Id, Ctx));
	}
}

template<EMemberPresence Occupancy, typename ContextType>
void SaveStructMember(FMemberBuilder& Out, const void* Struct, FValidBaseline Base, const void* Default, FMemberId Name, const ContextType& Ctx, FStructMemberBinding Member)
{
	FValidBaseline MemberBase(At(Default, Member.Offset));
	if constexpr (Occupancy == EMemberPresence::RequireAll)
	{
		Out.AddStruct(Name, Member.Id, SaveStructDelta(At(Struct, Member.Offset), MemberBase, Member.Id, Ctx));
	}
	else
	{
		if (FBuiltStruct* BuiltStruct = SaveStructDeltaIfDiff(At(Struct, Member.Offset), MemberBase, Member.Id, Ctx))
		{
			Out.AddStruct(Name, Member.Id, BuiltStruct);
		}
	}
}

//////////////////////////////////////////////////////////////////////////

template<EMemberPresence Occupancy, typename BaselineType, typename ContextType>
void SaveSchemaBoundStructDelta(FMemberBuilder& Out, const void* Struct, BaselineType Base, const FSchemaBinding& Schema, const FStructDeclaration& Declaration, const ContextType& Ctx)
{
	FMemberVisitor It(Schema);
	if (Declaration.Super)
	{
		FBindId SuperId = It.GrabSuper();
		check(LowerCast(SuperId) == Declaration.Super);

		const FStructDeclaration& SuperDecl = SaveSuperStructDelta(Out, Struct, Base, SuperId, Ctx);
		Out.BuildSuperStruct(Ctx.Scratch, SuperDecl, Ctx.Schemas.GetDebug());
	}

	const void* Default = Base.Get();

	for (FMemberId Name : Declaration.GetMemberOrder())
	{
		switch (It.PeekKind())
		{
		case EMemberKind::Leaf:		SaveLeafMember<Occupancy>(Out, Struct, Base, Default, Name, Ctx, It.GrabLeaf());	 break;
		case EMemberKind::Range:	SaveRangeMember<Occupancy>(Out, Struct, Base, Default, Name, Ctx, It.GrabRange());	 break;
		case EMemberKind::Struct:	SaveStructMember<Occupancy>(Out, Struct, Base, Default, Name, Ctx, It.GrabStruct()); break;
		}
	}
	checkSlow(!It.HasMore());
}

template<typename BaselineType, typename ContextType>
const FStructDeclaration& SaveStructDelta(FMemberBuilder& Out, const void* Struct, BaselineType Base, FBindId Id, const ContextType& Ctx)
{
	const FStructDeclaration* Declaration = nullptr;
	if (ICustomBinding* Custom = Ctx.Customs.FindStructToSave(Id, /* out */ Declaration))
	{
		if (Declaration->Occupancy == EMemberPresence::RequireAll)
		{
			Custom->SaveCustom(Out, Struct, Base, Ctx);
		}
		else
		{
			SaveCustom(Custom, Out, Struct, Base, Id, Ctx);
		}
	}
	else
	{
		const FSchemaBinding& Schema = Ctx.Schemas.GetStruct(Id, /* out */ Declaration);
		if (Declaration->Occupancy == EMemberPresence::RequireAll)
		{
			SaveSchemaBoundStructDelta<EMemberPresence::RequireAll>(Out, Struct, Base, Schema, *Declaration, Ctx);
		}
		else
		{
			SaveSchemaBoundStructDelta<EMemberPresence::AllowSparse>(Out, Struct, Base, Schema, *Declaration, Ctx);
		}
	}
	return *Declaration;
}

template<typename BaselineType>
const FStructDeclaration& SaveStructDelta(FMemberBuilder& Out, const void* Struct, BaselineType Baseline, FBindId Id, const FSaveContext& Ctx)
{
	static_assert(!std::is_same_v<BaselineType, FBaseline>, "Expecting specialized BaselineType");
	if (Ctx.Defaults)
	{
		return SaveStructDelta(Out, Struct, Baseline, Id, static_cast<const FValidDefaultsContext&>(Ctx));
	}
	else
	{
		return SaveStructDelta(Out, Struct, Baseline, Id, static_cast<const FNoDefaultsContext&>(Ctx));
	}
}

const FStructDeclaration& SaveStructDelta(FMemberBuilder& Out, const void* Struct, FBaseline Base, FBindId Id, const FSaveContext& Ctx)
{
	if (Base.Get())
	{
		return SaveStructDelta(Out, Struct, FValidBaseline{ Base }, Id, Ctx);
	}
	else if (Base.Super().Get())
	{
		return SaveStructDelta(Out, Struct, FSuperBaseline{ Base }, Id, Ctx);
	}
	else
	{
		return SaveStructDelta(Out, Struct, FNoBaseline{}, Id, Ctx);
	}
}

template<typename BaselineType, typename ContextType>
FBuiltStruct* SaveStructDelta(const void* Struct, BaselineType Base, FBindId Id, const ContextType& Ctx)
{
	FMemberBuilder Out;
	const FStructDeclaration& Declaration = SaveStructDelta(Out, Struct, Base, Id, Ctx);
	return Out.BuildAndReset(Ctx.Scratch, Declaration, Ctx.Schemas.GetDebug());
}

template<typename ContextType>
FBuiltStruct* SaveStructDeltaIfDiff(const void* Struct, FValidBaseline Base, FBindId Id, const ContextType& Ctx)
{
	FMemberBuilder Out;
	const FStructDeclaration* Declaration;
	if (ICustomBinding* Custom = Ctx.Customs.FindStructToSave(Id, /* out */ Declaration))
	{
		SaveCustomIfDiff(Custom, Out, Struct, Base, Id, Ctx);
	}
	else
	{
		const FSchemaBinding& Schema = Ctx.Schemas.GetStruct(Id, /* out */ Declaration);
		if (Declaration->Occupancy == EMemberPresence::RequireAll)
		{
			const void* Default = Base.Get();
			check(Default);
			if (DiffStructs(Struct, Default, Id, Ctx))
			{
				SaveSchemaBoundStructDelta<EMemberPresence::RequireAll>(Out, Struct, Base, Schema, *Declaration, Ctx);
			}
		}
		else
		{
			SaveSchemaBoundStructDelta<EMemberPresence::AllowSparse>(Out, Struct, Base, Schema, *Declaration, Ctx);
		}
	}
	return Out.IsEmpty() ? nullptr : Out.BuildAndReset(Ctx.Scratch, *Declaration, Ctx.Schemas.GetDebug());
}

//////////////////////////////////////////////////////////////////////////

template<class SaverType, typename InnerContextType>
[[nodiscard]] inline FBuiltRange* SaveRangeItems(FSaveRangeContext& ReadCtx, const IItemRangeBinding& Binding, const FSaveContext& OuterCtx, InnerContextType InnerCtx)
{
	const uint64 NumTotal = ReadCtx.Items.NumTotal;
	SaverType Saver(OuterCtx.Scratch, NumTotal, InnerCtx);
	while (true)
	{
		check(ReadCtx.Items.Slice.Num > 0);
		Saver.Append(ReadCtx.Items.Slice, ReadCtx.Items.Stride, InnerCtx, OuterCtx);
	
		ReadCtx.Request.NumRead += ReadCtx.Items.Slice.Num;
		if (ReadCtx.Request.NumRead >= NumTotal)
		{
			check(ReadCtx.Request.NumRead == NumTotal);	
			return Saver.Finish();
		}

		Binding.ReadItems(ReadCtx);	
	}
}

template<class SaverType, typename InnerContextType>
[[nodiscard]] FBuiltRange* SaveNonLeafRange(const void* Range, const IItemRangeBinding& Binding, const FSaveContext& OuterCtx, InnerContextType InnerCtx)
{
	FSaveRangeContext ReadCtx = { { Range } };
	Binding.ReadItems(ReadCtx);

	if (ReadCtx.Items.NumTotal)
	{
		return SaveRangeItems<SaverType>(ReadCtx, Binding, OuterCtx, InnerCtx);
	}
	
	return nullptr;
}

[[nodiscard]] static FBuiltRange* SaveLeafRange(const void* Range, const IItemRangeBinding& Binding, const FSaveContext& OuterCtx, ELeafWidth Width)
{
	SIZE_T LeafSize = SizeOf(Width);
	FSaveRangeContext ReadCtx = { { Range } };
	Binding.ReadItems(ReadCtx);

	if (const uint64 NumTotal = ReadCtx.Items.NumTotal)
	{
		if (ReadCtx.Items.Stride == LeafSize)
		{
			return SaveRangeItems<FLeafRangeSaver>(ReadCtx, Binding, OuterCtx, LeafSize);
		}
		else switch (Width)
		{
			case ELeafWidth::B8:	return SaveRangeItems<TStridingLeafRangeSaver<1>>(ReadCtx, Binding, OuterCtx, LeafSize);
			case ELeafWidth::B16:	return SaveRangeItems<TStridingLeafRangeSaver<2>>(ReadCtx, Binding, OuterCtx, LeafSize);
			case ELeafWidth::B32:	return SaveRangeItems<TStridingLeafRangeSaver<4>>(ReadCtx, Binding, OuterCtx, LeafSize);
			case ELeafWidth::B64:	return SaveRangeItems<TStridingLeafRangeSaver<8>>(ReadCtx, Binding, OuterCtx, LeafSize);
		}
	}

	return nullptr;
}

FBuiltRange* SaveLeafRange(const void* Range, const ILeafRangeBinding& Binding, FUnpackedLeafType Leaf, const FSaveContext& Ctx)
{
	FLeafRangeAllocator Allocator(Ctx.Scratch, Leaf);
	Binding.SaveLeaves(Range, Allocator);
	return Allocator.GetAllocatedRange();
}

inline const FStructDeclaration& GetDeclaration(const FSaveContext& Ctx, FBindId BindId)
{
	if (const FStructDeclaration* Out = Ctx.Customs.FindDeclaration(BindId))
	{
		return *Out;
	}

	return Ctx.Schemas.GetDeclaration(BindId);
}

[[nodiscard]] static FBuiltRange* SaveStructRange(const void* Range, const IItemRangeBinding& ItemBinding, const FNoDefaultsContext& Ctx, FBindId Id)
{
	return SaveNonLeafRange<FInternalStructRangeSaver>(Range, ItemBinding, Ctx, Id);
}

[[nodiscard]] static FBuiltRange* SaveStructRange(const void* Range, const IItemRangeBinding& ItemBinding, const FValidDefaultsContext& Ctx, FBindId Id)
{
	if (GetDeclaration(Ctx, Id).Occupancy == EMemberPresence::AllowSparse)
	{
		if (const void* Struct = Ctx.Defaults->Find(Id))
		{
			FDefaultStruct Default = { Id, Struct };
			return SaveNonLeafRange<FInternalStructRangeDeltaSaver>(Range, ItemBinding, Ctx, Default);
		}
	}
	return SaveNonLeafRange<FInternalStructRangeSaver>(Range, ItemBinding, Ctx, Id);
}

template<typename ContextType>
[[nodiscard]] FBuiltRange* SaveRange(const void* Range, FRangeMemberBinding Member, const ContextType& Ctx)
{
	FRangeBinding Binding = Member.RangeBindings[0];
	FMemberBindType InnerType = Member.InnerTypes[0];

	if (Binding.IsLeafBinding())
	{
		return SaveLeafRange(Range, Binding.AsLeafBinding(), UnpackNonBitfield(InnerType.AsLeaf()), Ctx);
	}

	const IItemRangeBinding& ItemBinding = Binding.AsItemBinding();
	switch (InnerType.GetKind())
	{
	case EMemberKind::Leaf:		return SaveLeafRange(Range, ItemBinding, Ctx, GetItemWidth(InnerType.AsLeaf()));
	case EMemberKind::Range:	return SaveNonLeafRange<FInternalNestedRangeSaver>(Range, ItemBinding, Ctx, GetInnerRange(Member));
	case EMemberKind::Struct:	return SaveStructRange(Range, ItemBinding, Ctx, Member.InnermostId.Get().AsStructBindId());
	}

	check(false);
	return nullptr;
}

//////////////////////////////////////////////////////////////////////////

[[nodiscard]] static FBuiltRange* SaveRangeItem(const uint8* Range, FRangeMemberBinding Member, const FSaveContext& Ctx)
{ 
	return SaveRange(Range, Member, Ctx);
}

[[nodiscard]] static FBuiltStruct* SaveRangeItem(const uint8* Struct, FBindId Id, const FSaveContext& Ctx)
{
	return SaveStruct(Struct, Id, Ctx);
}

[[nodiscard]] static FBuiltStruct* SaveRangeItem(const uint8* Struct, FDefaultStruct Default, const FSaveContext& Ctx)
{
	return SaveStructDelta(Struct, FValidBaseline(Default.Struct), Default.Id, static_cast<const FValidDefaultsContext&>(Ctx));
}

[[nodiscard]] static FMemberType* CreateInnerRangeTypes(FScratchAllocator& Scratch, uint32 NumInnerTypes, const FMemberBindType* InnerTypes)
{
	if (NumInnerTypes <= 1)
	{
		return nullptr;
	}

	FMemberType* Out = Scratch.AllocateArray<FMemberType>(NumInnerTypes);
	for (uint32 Idx = 0; Idx < NumInnerTypes; ++Idx)
	{
		Out[Idx] = ToMemberType(InnerTypes[Idx]);
	}
	return Out;
}

[[nodiscard]] FMemberSchema CreateRangeSchema(FScratchAllocator& Scratch, FRangeMemberBinding Member)
{
	FMemberType* InnerRangeTypes = CreateInnerRangeTypes(Scratch, Member.NumRanges, Member.InnerTypes);
	return { FMemberType(Member.RangeBindings[0].GetSizeType()), ToMemberType(Member.InnerTypes[0]), Member.NumRanges, Member.InnermostId, InnerRangeTypes };
}

////////////////////////////////////////////////////////////////////////////////////////////////

static bool DiffItem(const uint8* A, const uint8* B, const FSaveContext& Ctx, FRangeMemberBinding Member)
{
	FRangeBinding Binding = Member.RangeBindings[0];
	FMemberBindType InnerType = Member.InnerTypes[0];

	if (Binding.IsLeafBinding())
	{
		return Binding.AsLeafBinding().DiffLeaves(A, B);
	}

	const IItemRangeBinding& ItemBinding = Binding.AsItemBinding();
	switch (InnerType.GetKind())
	{
	case EMemberKind::Leaf:		return DiffItemRange(A, B, ItemBinding, Ctx, SizeOf(GetItemWidth(InnerType.AsLeaf())));
	case EMemberKind::Range:	return DiffItemRange(A, B, ItemBinding, Ctx, GetInnerRange(Member));
	case EMemberKind::Struct:	return DiffItemRange(A, B, ItemBinding, Ctx, Member.InnermostId.Get().AsStructBindId());
	}

	check(false);
	return false;
}

static bool DiffItem(const uint8* A, const uint8* B, const FSaveContext& Ctx, FBindId Id)
{
	if (const ICustomBinding* Custom = Ctx.Customs.FindStruct(Id))
	{
		return Custom->DiffCustom(A, B, Ctx);
	}
	
	bool bOut = false;
	for (FMemberVisitor It(Ctx.Schemas.GetStruct(Id)); It.HasMore() && !bOut; )
	{
		uint32 Offset = It.PeekOffset();
		const uint8* ItemA = A + Offset;
		const uint8* ItemB = B + Offset;

		switch (It.PeekKind())
		{
		case EMemberKind::Leaf:		bOut = !!DiffLeaf(ItemA, ItemB, It.GrabLeaf().Leaf);	break;
		case EMemberKind::Range:	bOut = DiffItem(ItemA, ItemB, Ctx, It.GrabRange());		break;
		case EMemberKind::Struct:	bOut = DiffItem(ItemA, ItemB, Ctx, It.GrabStruct().Id);	break;
		}
	}

	return bOut;
}

//////////////////////////////////////////////////////////////////////////
// Public API

void SaveMember(FMemberBuilder& Out, const void* Struct, FMemberId Name, const FSaveContext& Ctx, FLeafMemberBinding Member)
{
	FUnpackedLeafType Type = ToUnpackedLeafType(Member.Leaf);
	Out.AddLeaf(Name, Type, Member.Enum, SaveLeaf(At(Struct, Member.Offset), Member.Leaf));
}

void SaveMember(FMemberBuilder& Out, const void* Struct, FMemberId Name, const FSaveContext& Ctx, FRangeMemberBinding Member)
{
	Out.AddRange(Name, { CreateRangeSchema(Ctx.Scratch, Member), SaveRange(At(Struct, Member.Offset), Member, Ctx) });
}

void SaveMember(FMemberBuilder& Out, const void* Struct, FMemberId Name, const FSaveContext& Ctx, FStructMemberBinding Member)
{
	if (Ctx.Defaults)
	{
		SaveStructMember<EMemberPresence::RequireAll>(Out, Struct, FNoBaseline{}, nullptr, Name, static_cast<const FValidDefaultsContext&>(Ctx), Member);
	}
	else
	{
		SaveStructMember<EMemberPresence::RequireAll>(Out, Struct, FNoBaseline{}, nullptr, Name, static_cast<const FNoDefaultsContext&>(Ctx), Member);
	}
}

FBuiltRange* SaveRange(const void* Range, FRangeMemberBinding Member, const FSaveContext& Ctx)
{
	if (Ctx.Defaults)
	{
		return SaveRange(Range, Member, static_cast<const FValidDefaultsContext&>(Ctx));
	}
	else
	{
		return SaveRange(Range, Member, static_cast<const FNoDefaultsContext&>(Ctx));
	}
}

FBuiltStruct* SaveStructDelta(const void* Struct, FBaseline Base, FBindId Id, const FSaveContext& Ctx)
{
	FMemberBuilder Out;
	const FStructDeclaration& Declaration = SaveStructDelta(Out, Struct, Base, Id, Ctx);
	return Out.BuildAndReset(Ctx.Scratch, Declaration, Ctx.Schemas.GetDebug());
}

FBuiltStruct* SaveStructDeltaIfDiff(const void* Struct, FBaseline Base, FBindId Id, const FSaveContext& Ctx)
{
	if (Base.Get())
	{
		if (Ctx.Defaults)
		{
			return SaveStructDeltaIfDiff(Struct, FValidBaseline(Base), Id, static_cast<const FValidDefaultsContext&>(Ctx));
		}
		else
		{
			return SaveStructDeltaIfDiff(Struct, FValidBaseline(Base), Id, static_cast<const FNoDefaultsContext&>(Ctx));
		}
	}
	else if (Ctx.Defaults)
	{
		if (const void* Default = Ctx.Defaults->Find(Id))
		{
			return SaveStructDeltaIfDiff(Struct, FValidBaseline(Default), Id, static_cast<const FValidDefaultsContext&>(Ctx));
		}
		else
		{
			return SaveStructDelta(Struct, FNoBaseline{}, Id, static_cast<const FValidDefaultsContext&>(Ctx));
		}
	}
	return nullptr;
}

FBuiltStruct* SaveStruct(const void* Struct, FBindId Id, const FSaveContext& Ctx)
{
	if (Ctx.Defaults)
	{
		return SaveStructDelta(Struct, FNoBaseline{}, Id, static_cast<const FValidDefaultsContext&>(Ctx));
	}
	else
	{
		return SaveStructDelta(Struct, FNoBaseline{}, Id, static_cast<const FNoDefaultsContext&>(Ctx));
	}
}

void SaveSuper(FMemberBuilder& Out, const void* Super, FBindId SuperId, const FSaveContext& Ctx)
{
	SaveSuperDelta(Out, Super, FBaseline(nullptr), SuperId, Ctx);
}

void SaveSuperDelta(FMemberBuilder& Out, const void* Super, FBaseline SuperBase, FBindId SuperId, const FSaveContext& Ctx)
{
	const FStructDeclaration& Declaration = SaveStructDelta(Out, Super, SuperBase, SuperId, Ctx);
	Out.BuildSuperStruct(Ctx.Scratch, Declaration, Ctx.Schemas.GetDebug());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FRangeSaverBase::FRangeSaverBase(FScratchAllocator& Scratch, uint64 Num, SIZE_T ItemSize)
: Range(FBuiltRange::Create(Scratch, Num, ItemSize))
, It(Range->Data)
#if DO_CHECK
, End(It + Num * ItemSize)
#endif
{}

} // namespace PlainProps
