// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsBindCtti.h"
#include "PlainPropsDeclare.h"
#include "PlainPropsIndex.h"
#include "PlainPropsTypes.h"
#include "PlainPropsUeCoreBindings.h"
#include "Containers/Map.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/ScriptDelegateFwd.h"

struct FFieldPath;
struct FInstancedStruct;
struct FInstancedStructContainer;

namespace PlainProps::UE
{

struct FDefaultInstance { uint64 Ptr; };

class FDefaultStructs final : public IDefaultStructs
{
public:
	~FDefaultStructs();
	void									Bind(FBindId Id, const UScriptStruct* Struct);
	PLAINPROPSUOBJECT_API void				BindZeroes(FBindId Id, SIZE_T Size, uint32 Alignment);
	PLAINPROPSUOBJECT_API void				BindStatic(FBindId Id, const void* Struct);
	PLAINPROPSUOBJECT_API void				Drop(FBindId Id);
	virtual const void*						Find(FBindId Id) override;

	template<class T>
	void									BindZeroes(FBindId Id) { BindZeroes(Id, sizeof(T), alignof(T)); }

private:
	FMutableMemoryView						Zeroes;
	TBitArray<>								Instanced;
	TMap<FBindId, FDefaultInstance>			Instances;
	TBitArray<>								Bound;

	void									ReserveFlags(uint32 Idx);
};

struct FCommonScopeIds
{
	explicit FCommonScopeIds(TIdIndexer<FSensitiveName>& Names);
	
	FScopeId					CoreUObject;
	FScopeId					Engine; // Move out?
	FScopeId					VerseNative;
};

struct FCommonTypenameIds
{
	explicit FCommonTypenameIds(TIdIndexer<FSensitiveName>& Names);
	
	FConcreteTypenameId			Optional;
	FConcreteTypenameId			Map;
	FConcreteTypenameId			Set;
	FConcreteTypenameId			Pair;
	FConcreteTypenameId			LeafArray;
	FConcreteTypenameId			TrivialArray;
	FConcreteTypenameId			NonTrivialArray;
	FConcreteTypenameId			StaticArray;
	FConcreteTypenameId			TrivialOptional;
	FConcreteTypenameId			IntrusiveOptional;
	FConcreteTypenameId			NonIntrusiveOptional;
	FConcreteTypenameId			String;
	FConcreteTypenameId			Utf8String;
	FConcreteTypenameId			AnsiString;
	FConcreteTypenameId			VerseString;
};

struct FCommonEnumIds
{
	explicit FCommonEnumIds(const FCommonScopeIds& Scopes, TIdIndexer<FSensitiveName>& Names);
	
	FEnumId						PixelFormat;
};

struct FCommonPropertyStructIds
{
	explicit FCommonPropertyStructIds(const FCommonScopeIds& Scopes, TIdIndexer<FSensitiveName>& Names);

	FDualStructId				Property;
	FDualStructId				Int8Property;
	FDualStructId				ByteProperty;
	FDualStructId				IntProperty;
	FDualStructId				FloatProperty;
	FDualStructId				UInt64Property;
	FDualStructId				ClassProperty;
	FDualStructId				UInt32Property;
	FDualStructId				InterfaceProperty;
	FDualStructId				NameProperty;
	FDualStructId				StrProperty;
	FDualStructId				ObjectProperty;
	FDualStructId				BoolProperty;
	FDualStructId				UInt16Property;
	FDualStructId				StructProperty;
	FDualStructId				ArrayProperty;
	FDualStructId				Int64Property;
	FDualStructId				DelegateProperty;
	FDualStructId				NumericProperty;
	FDualStructId				MulticastDelegateProperty;
	FDualStructId				ObjectPropertyBase;
	FDualStructId				WeakObjectProperty;
	FDualStructId				LazyObjectProperty;
	FDualStructId				SoftObjectProperty;
	FDualStructId				TextProperty;
	FDualStructId				Int16Property;
	FDualStructId				DoubleProperty;
	FDualStructId				SoftClassProperty;
	FDualStructId				MapProperty;
	FDualStructId				SetProperty;
	FDualStructId				EnumProperty;
	FDualStructId				MulticastInlineDelegateProperty;
	FDualStructId				MulticastSparseDelegateProperty;
	FDualStructId				FieldPathProperty;
	FDualStructId				OptionalProperty;
	FDualStructId				Utf8StrProperty;
	FDualStructId				AnsiStrProperty;

	TStaticArray<FOptionalStructId, 64> PrimitiveIds;
};

struct FCommonStructIds
{
	explicit FCommonStructIds(const FCommonScopeIds& Scopes, TIdIndexer<FSensitiveName>& Names);
	
	FDualStructId				Name;
	FDualStructId				Text;
	FDualStructId				Guid;
	FDualStructId				FieldPath;
	FDualStructId				Struct;
	FDualStructId				Class;
	FDualStructId				Function;
	FDualStructId				ScriptStruct;
	FDualStructId				UserDefinedStruct;
	FDualStructId				SoftObjectPath;
	FDualStructId				ClassPtr;
	FDualStructId				ObjectPtr;
	FDualStructId				WeakObjectPtr;
	FDualStructId				LazyObjectPtr;
	FDualStructId				SoftObjectPtr;
	FDualStructId				ScriptInterface;
	FDualStructId				Delegate;
	FDeclId						MulticastDelegate;
	FBindId						MulticastInlineDelegate;
	FDualStructId				MulticastSparseDelegate;
	FDualStructId				DynamicallyTypedValue;
	FDualStructId				ReferencePropertyValue;
	FDualStructId				PropertyBag;
	FDualStructId				InstancedStruct;
	FDualStructId				InstancedStructContainer;
};

struct FCommonMemberIds
{
	explicit FCommonMemberIds(TIdIndexer<FSensitiveName>& Names);
	
	FMemberId					Key;
	FMemberId					Value;
	FMemberId					Assign;
	FMemberId					Remove;
	FMemberId					Insert;
	FMemberId					Modify;
	FMemberId					Id;
	FMemberId					Object;
	FMemberId					Function;
	FMemberId					Invocations;
	FMemberId					Path;
	FMemberId					Owner;
	FMemberId					Items;
	FMemberId					DefaultStructInstance;
	FMemberId					ClassDefaultObject;
};

struct FVerseTypenameIds
{
	explicit FVerseTypenameIds(const FCommonScopeIds& Scopes, TIdIndexer<FSensitiveName>& Names);

	FDualStructId Null;       // Null
	FDualStructId Logic;      // bool
	FDualStructId Int64;      // int64
	FDualStructId Float;      // double
	FDualStructId Char8;      // verse::char8
	FDualStructId Char32;     // verse::char32
	FDualStructId Function;	  // FVerseFunction
};

// temporary non-intrusive mapping from UEnum->FEnumId and UStruct->FBindId,
// these ids will be owned directly by UEnum and UStruct in a future integration
struct FDynamicIds
{
	void			AddEnum(const UEnum* Enum, FEnumId Id)			{ Enums.Add(Enum, Id); }
	void			AddStruct(const UStruct* Struct, FBindId Id)
	{
		// Don't store the new id when adding a duplicated schema for a nested schema struct a in custom binding.
		// Todo: Can be cleaned up when interleaving custom binding members with schema members.
		if (!Structs.Contains(Struct))
		{
			Structs.Add(Struct, FDualStructId(Id));
		}
	}

	FEnumId			GetEnum(const UEnum* Enum) const				{ return Enums.FindChecked(Enum); }
	FDualStructId	GetStruct(const UStruct* Struct) const			{ return Structs.FindChecked(Struct); }

	FDualStructId	DropStruct(const UStruct* Struct)
	{ 
		FDualStructId Id({});
		Structs.RemoveAndCopyValue(Struct, Id);
		return Id;
	}

private:
	TMap<const UEnum*, FEnumId> Enums;
	TMap<const UStruct*, FDualStructId> Structs;
};

struct FMemberMetadata
{
	bool IsValid() const { return !Flags.IsEmpty(); }
	void Reset() { Flags.Empty(); }

	TArray<EPropertyFlags> Flags;
};

struct FMetadataBindings
{
	explicit FMetadataBindings(FDebugIds In) : Debug(In) {}

	void 							BindMetadata(FBindId Id, TConstArrayView<EPropertyFlags> Members);
	void							DropMetadata(FBindId Id);

	TConstArrayView<EPropertyFlags> GetMemberFlags(FBindId Id) const;

private:
	TArray<FMemberMetadata> Metadatas;
	FDebugIds				Debug;
};

struct FGlobals
{
	FGlobals();

	TIdIndexer<FSensitiveName>	Names;
	FEnumDeclarations			Enums;
	FSchemaBindings				Schemas;
	FMetadataBindings 			Metadatas;
	FCustomBindingsBottom		Customs;
	FDefaultStructs				Defaults;
	FCommonScopeIds				Scopes;
	FCommonEnumIds				EnumIds;
	FCommonStructIds			Structs;
	FCommonPropertyStructIds	Properties;
	FCommonTypenameIds			Typenames;
	FCommonMemberIds			Members;
	FDynamicIds					DynamicIds;
	FVerseTypenameIds			VerseTypenames;
	//Upgrade::FHistory			Upgrades;
	FDebugIds					Debug;
};
PLAINPROPSUOBJECT_API extern FGlobals GUE;

struct FRuntimeIds
{
	static FNameId				IndexName(FAnsiStringView Name)						{ return GUE.Names.MakeName(FName(Name)); }
	static FMemberId			IndexMember(FAnsiStringView Name)					{ return GUE.Names.NameMember(FName(Name)); }
	static FMemberId			IndexNumeral(uint16 Numeral)						{ return GUE.Names.IndexMemberNumeral(Numeral); }
	static FNumeralSequence		IndexNumerals(uint32 N)								{ return GUE.Names.IndexMemberNumerals(N); }
	static FConcreteTypenameId	IndexTypename(FAnsiStringView Name)					{ return GUE.Names.NameType(FName(Name)); }
	static FConcreteTypenameId	IndexDecimal(uint64 Parameter)						{ return GUE.Names.IndexTypenameDecimal(Parameter); }
	static FFlatScopeId			IndexScope(FAnsiStringView Name)					{ return GUE.Names.NameScope(FName(Name)); }
	static FEnumId				IndexEnum(FScopeId Scope, FAnsiStringView Name)		{ return GUE.Names.IndexEnum({Scope, GUE.Names.MakeTypename(Name)}); }
	static FStructId			IndexStruct(FScopeId Scope, FAnsiStringView Name)	{ return GUE.Names.IndexStruct({Scope, GUE.Names.MakeTypename(Name)}); }
	static FEnumId				IndexEnum(FType Type)								{ return GUE.Names.IndexEnum(Type); }
	static FStructId			IndexStruct(FType Type)								{ return GUE.Names.IndexStruct(Type); }

	static FIdIndexerBase&		GetIndexer()										{ return GUE.Names; }
};

struct FDefaultRuntime
{
	using Ids = FRuntimeIds;
	template<class T> using CustomBindings = TCustomBind<T>;

	static FEnumDeclarations&	GetEnums()			{ return GUE.Enums; }
	static FSchemaBindings&		GetSchemas()		{ return GUE.Schemas; }
	static FCustomBindings&		GetCustoms()		{ return GUE.Customs; }
	static IDefaultStructs*		GetDefaults()		{ return nullptr; }
};

struct FDeltaRuntime : FDefaultRuntime
{
	template<class T> using CustomBindings = TCustomDeltaBind<T>;

	static IDefaultStructs*		GetDefaults()		{ return &GUE.Defaults; }
};

//////////////////////////////////////////////////////////////////////////

static constexpr ESizeType DefaultRangeMax = RangeSizeOf(FDefaultAllocator::SizeType{});

inline FMemberSpec DefaultRangeOf(FMemberSpec Item) { return FMemberSpec(DefaultRangeMax, Item); }

template<uint32 N>
using TPropertySpecifier = TCustomSpecifier<FRuntimeIds, N>;

// Default runtime scope to declare a ctti reflected native enum
template<typename Enum, EEnumMode Mode>
using TScopedDefaultEnumDeclaration = TScopedEnumDeclaration<Enum, Mode, FDefaultRuntime>;

// Runtime scope to declare and custom bind an override for a schema bound UStruct
template<class T, class Runtime, typename CustomBinding>
struct TScopedUStructBinding : TScopedStructBinding<T, Runtime, CustomBinding>
{
	TScopedUStructBinding()
	: TScopedStructBinding<T, Runtime, CustomBinding>(GUE.DynamicIds.GetStruct(T::StaticStruct()))
	{}
};

// Runtime scope to declare and custom bind an override for a schema bound UClass
template<class T, class Runtime, typename CustomBinding>
struct TScopedUClassBinding : TScopedStructBinding<T, Runtime, CustomBinding>
{
	TScopedUClassBinding()
	: TScopedStructBinding<T, Runtime, CustomBinding>(GUE.DynamicIds.GetStruct(T::StaticClass()))
	{}
};

// Default runtime scope to declare and custom bind an override for a schema bound UStruct
template<class T, typename CustomBinding>
using TScopedDefaultUStructBinding = TScopedUStructBinding<T, FDefaultRuntime, CustomBinding>;

// Default runtime scope to declare and custom bind an override for a schema bound UClass
template<class T, typename CustomBinding>
using TScopedDefaultUClassBinding = TScopedUClassBinding<T, FDefaultRuntime, CustomBinding>;

//////////////////////////////////////////////////////////////////////////

template <Enumeration E>
struct TUEnumAsByteBinding : ICustomBinding
{
	using Type = TEnumAsByte<E>;

	const FMemberId				MemberIds[1];
	const FEnumId				EnumId;

	TUEnumAsByteBinding(TPropertySpecifier<1>& Spec)
	: MemberIds{GUE.Members.Value}
	, EnumId(GetEnumId<FRuntimeIds, E>())
	{
		static_assert(sizeof(Type) == 1);
		Spec.Members[0] = FMemberSpec(ELeafType::Enum, ELeafWidth::B8, EnumId);
	}

	void Save(FMemberBuilder& Dst, const TEnumAsByte<E>& Src, const TEnumAsByte<E>* Default, const FSaveContext& Ctx) const
	{
		Dst.AddEnum(MemberIds[0], EnumId, Src.GetIntValue());
	}
	static void Plan(FMemcpyLoadPlan& Out) { Out.Size = sizeof(Type); }
	static bool Diff(TEnumAsByte<E> A, TEnumAsByte<E> B, const FBindContext&) { return A != B; }
};

//////////////////////////////////////////////////////////////////////////
struct FFieldPathBinding : ICustomBinding
{
	using Type = FFieldPath;
	const FMemberId MemberIds[2];

	FFieldPathBinding(TPropertySpecifier<2>& Spec);

	void			Save(FMemberBuilder& Dst, const Type& Src, const Type* Default, const FSaveContext&) const;
	void			Load(Type& Dst, FStructLoadView Src, ECustomLoadMethod Method) const;
	static bool		Diff(const Type& A, const Type& B, const FBindContext&);
};

struct FDelegateBinding : ICustomBinding
{
	using Type = FScriptDelegate;
	const FMemberId MemberIds[2];

	FDelegateBinding(TPropertySpecifier<2>& Spec);
	
	void			Save(FMemberBuilder& Dst, const Type& Src, const Type* Default, const FSaveContext&) const;
	void			Load(Type& Dst, FStructLoadView Src, ECustomLoadMethod Method) const;
	static bool		Diff(const Type& A, const Type& B, const FBindContext&);
};

struct FMulticastInlineDelegateBinding : ICustomBinding
{
	using Type = FMulticastScriptDelegate;
	const FMemberId MemberIds[1];

	FMulticastInlineDelegateBinding(TPropertySpecifier<1>& Spec);
	
	void			Save(FMemberBuilder& Dst, const Type& Src, const Type* Default, const FSaveContext&) const;
	void			Load(Type& Dst, FStructLoadView Src, ECustomLoadMethod Method) const;
	static bool		Diff(const Type& A, const Type& B, const FBindContext&);
};

//////////////////////////////////////////////////////////////////////////

struct FInstancedStructBinding : ICustomBinding
{
	using Type = FInstancedStruct;
	const FMemberId MemberIds[2];

	FInstancedStructBinding(TPropertySpecifier<2>& Spec);

	void			Save(FMemberBuilder& Dst, const Type& Src, const Type* Default, const FSaveContext&) const;
	void			Load(Type& Dst, FStructLoadView Src, ECustomLoadMethod Method) const;
	static bool		Diff(const Type& A, const Type& B, const FBindContext&);
};

//////////////////////////////////////////////////////////////////////////

struct FInstancedStructContainerBinding : ICustomBinding, IItemRangeBinding
{
	using Type = FInstancedStructContainer;
	const FMemberId			MemberIds[1];

	using SizeType = int32;
	inline static constexpr std::string_view RangeBindName = "InstancedStructContainer";

	FInstancedStructContainerBinding(TPropertySpecifier<1>& Spec);

	void			Save(FMemberBuilder& Dst, const Type& Src, const Type* Default, const FSaveContext& Ctx) const;
	void			Load(Type& Dst, FStructLoadView Src, ECustomLoadMethod Method) const;
	bool			Diff(const Type& A, const Type& B, const FBindContext& Ctx) const;

	virtual void	ReadItems(FSaveRangeContext& Ctx) const override;
	virtual void	MakeItems(FLoadRangeContext& Ctx) const override;
};

} // namespace PlainProps::UE

namespace PlainProps
{
template<Enumeration E> requires (requires { StaticEnum<E>(); })
struct TCustomBind<TEnumAsByte<E>> { using Type = UE::TUEnumAsByteBinding<E>; };

template<> struct TExternallyBound<FGuid, UE::FDefaultRuntime> : std::true_type {};
template<> struct TExternallyBound<FColor, UE::FDefaultRuntime> : std::true_type {};
template<> struct TExternallyBound<FLinearColor, UE::FDefaultRuntime> : std::true_type {};
template<> struct TExternallyBound<FTransform, UE::FDefaultRuntime> : std::true_type {};

// Enable usage of TObjectPtr<T> as members in ctti reflected structs
template<typename T> struct	TTypename<TObjectPtr<T>>	{ static_assert(!sizeof(T), "Unsupported type for TObjectPtr"); };
template<> struct TTypename<TObjectPtr<UClass>>			{ inline static constexpr std::string_view DeclName = "ClassPtr"; };
template<> struct TTypename<TObjectPtr<UObject>>		{ inline static constexpr std::string_view DeclName = "ObjectPtr"; };
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<TObjectPtr<UClass>>>()	{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<TObjectPtr<UObject>>>()	{ return UE::GUE.Scopes.CoreUObject; }

// custom bindings
template<> struct TCustomBind<FFieldPath> { using Type = UE::FFieldPathBinding; };
template<> struct TCustomBind<FScriptDelegate> { using Type = UE::FDelegateBinding; };
template<> struct TCustomBind<FMulticastScriptDelegate> { using Type = UE::FMulticastInlineDelegateBinding; };
template<> struct TCustomBind<FInstancedStruct> { using Type = UE::FInstancedStructBinding; };
template<> struct TCustomBind<FInstancedStructContainer> { using Type = UE::FInstancedStructContainerBinding; };

// Temporary way to tie certain Core types to /Script/CoreUObject scope
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FName>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FText>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FIntPoint>>()				{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FQuat>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FTransform>>()				{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FVector>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FVector4>>()				{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FGuid>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FColor>>()					{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FLinearColor>>()			{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<FFrameNumber>>()			{ return UE::GUE.Scopes.CoreUObject; }
template<> inline FScopeId GetOuterScope<UE::FRuntimeIds, TTypename<TRange<FFrameNumber>>>()	{ return UE::GUE.Scopes.CoreUObject; }

}
