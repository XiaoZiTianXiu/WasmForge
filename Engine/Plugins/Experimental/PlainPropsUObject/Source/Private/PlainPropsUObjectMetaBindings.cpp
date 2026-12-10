// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlainPropsUObjectMetaBindingsInternal.h"
#include "PlainPropsInternalPrivateMemberPtr.h"
#include "PlainPropsUObjectBindingsInternal.h"
#include "PlainPropsVisitSchema.h"
#include "Logging/StructuredLog.h"
#include "Misc/DefinePrivateMemberPtr.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UObject/Class.h"
#include "UObject/CoreNetTypes.h"
#include "UObject/LinkerLoad.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/EnumProperty.h"
#include "UObject/PropertyOptional.h"

#if WITH_EDITOR
#include "StructUtils/UserDefinedStructEditorUtils.h"
#endif

// Temp hacks. Long-term either add FProperty getters for ctor/dtor/hash function pointers 
// and delegate APIs for non-intrusive serialization or integrate PlainProps into Core/CoreUObject

UE_DEFINE_PRIVATE_MEMBER_PTR(TObjectPtr<UStruct>, GSuperStruct, UStruct, SuperStruct);

PRAGMA_DISABLE_DEPRECATION_WARNINGS
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(UClass_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(UClass, ClassDefaultObject, TObjectPtr<UObject>);
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()

#if WITH_METADATA
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(FField_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(FField,	MetaDataMap,					(TMap<FName, FString>*));
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()
#endif

PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(FProperty_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(FProperty, ElementSize,					int32);
PP_DEFINE_PRIVATE_MEMBER_PTR(FProperty, BlueprintReplicationCondition,	TEnumAsByte<ELifetimeCondition>);
PP_DEFINE_PRIVATE_MEMBER_PTR(FProperty, Offset_Internal,				int32);
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()

PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(FBoolProperty_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(FBoolProperty, FieldSize,	uint8);
PP_DEFINE_PRIVATE_MEMBER_PTR(FBoolProperty, ByteOffset,	uint8);
PP_DEFINE_PRIVATE_MEMBER_PTR(FBoolProperty, ByteMask,	uint8);
PP_DEFINE_PRIVATE_MEMBER_PTR(FBoolProperty, FieldMask,	uint8);
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()

PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(FEnumProperty_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(FEnumProperty, UnderlyingProp, FNumericProperty*);
PP_DEFINE_PRIVATE_MEMBER_PTR(FEnumProperty, Enum, TObjectPtr<UEnum>);
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()

PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_BEGIN(UUserDefinedStruct_Private)
PP_DEFINE_PRIVATE_MEMBER_PTR(UUserDefinedStruct, DefaultStructInstance, FUserStructOnScopeIgnoreDefaults);
PP_DEFINE_PRIVATE_MEMBER_NAMESPACE_END()

PRAGMA_ENABLE_DEPRECATION_WARNINGS

namespace UE::Private::Serialization
{
COREUOBJECT_API void HashObject(UObjectBase* Object);
COREUOBJECT_API void UnhashObject(UObjectBase* Object);
} // namespace UE::Private::Serialization

////////////////////////////////////////////////////////////////////////////////////////////////

namespace PlainProps::UE
{

static constexpr uint64 ParametricMask = CASTCLASS_FEnumProperty |
	CASTCLASS_FArrayProperty | CASTCLASS_FSetProperty | CASTCLASS_FMapProperty  | CASTCLASS_FOptionalProperty;

static FDualStructId GetPrimitivePropertyBindId(const FField* Property)
{
	uint64 Index = FMath::CountTrailingZeros64(Property->GetClass()->GetId());
	checkf(FPlatformMath::CountBits64(Property->GetClass()->GetId()) == 1, TEXT("'%s' (Id=%llx) is invalid"),
		*Property->GetFullName(), Property->GetClass()->GetId());
	checkf(GUE.Properties.PrimitiveIds[Index], TEXT("'%s' (Index=%llu) is unbound"), *Property->GetFullName(), Index);
	return FDualStructId(GUE.Properties.PrimitiveIds[Index].Get());
}

static FInnerPropertyId MakeInnerProperty(const FField* Property)
{
	return { Property->GetClass()->GetFName(), GetPrimitivePropertyBindId(Property) };
}

static FInnerPropertyId MakeInnerProperty(const FField* Property, FDualStructId Id)
{
	return { Property->GetClass()->GetFName(), Id };
}

static FDualStructId MakeParametricId(FDualStructId Id, TConstArrayView<FInnerPropertyId> Inners)
{
	FType Type = GUE.Names.Resolve(Id);
	TArray<FType, TInlineAllocator<2>> Params;
	for (const FInnerPropertyId& Inner : Inners)
	{
		Params.Add(GUE.Names.Resolve(Inner.Id));
	}
	return FDualStructId(GUE.Names.IndexStruct(GUE.Names.MakeParametricType(Type, Params)));
}

static FInnerPropertyId MakeInnerProperty(FType InnerType)
{
	const FConcreteTypenameId ConcreteName = InnerType.Name.IsParametric() 
		? GUE.Names.Resolve(InnerType.Name.AsParametric()).Name.Get()
		: InnerType.Name.AsConcrete();

	return { GUE.Names.ResolveName(ConcreteName.Id).ToName(), FDualStructId(GUE.Names.IndexStruct(InnerType)) };
}

////////////////////////////////////////////////////////////////////////////////////////////////

FPropertyBinding::FPropertyBinding(TPropertySpecifier<NumMembers>& Spec)
	: PropertyFlagsId(GetEnumId<Ids, EPropertyFlags>())
	, LifetimeConditionId(Ids::IndexEnum(GUE.Scopes.CoreUObject, "ELifetimeCondition")) // too early for GUE.DynamicIds.GetEnum
#if WITH_METADATA
	, MetaDataMapSerializer(Spec, MakeArrayView(&MemberIds[M::MetaDataMap], 1))
#endif
{
	// All FFields are FProperties so we can fold all FField members here for simplicity and efficiency
	Spec.Members[M::NamePrivate] = GUE.Structs.Name;
	Spec.Members[M::ArrayDim] = Specify<int32>();
	Spec.Members[M::ElementSize] = Specify<int32>();
	Spec.Members[M::PropertyFlags] = Specify<EPropertyFlags>(PropertyFlagsId);
	Spec.Members[M::RepIndex] = Specify<uint16>();
	// Todo: Cleanup TEnumAsByte reflection, for now specify/save/load the same enum8 type as the schema version, see FPropertyBinder::BindByte
	Spec.Members[M::BlueprintReplicationCondition] = FMemberSpec(ELeafType::Enum, ELeafWidth::B8, LifetimeConditionId);
#if WITH_METADATA
	Spec.Members[M::MetaDataMap] = MetaDataMapSerializer.SpecMember();
#endif
}

void FPropertyBinding::Save(FMemberBuilder& Dst, const FProperty& Src, const FProperty*, const FSaveContext& Ctx) const
{
	using namespace FProperty_Private;
	Dst.AddStruct(MemberIds[M::NamePrivate], GUE.Structs.Name, SaveStruct(&Src.NamePrivate, GUE.Structs.Name, Ctx));
	// Todo: Implement member-wise delta-serialization, depends on new SaveMemberDelta api
	Dst.Add(MemberIds[M::ArrayDim], Src.ArrayDim);
	Dst.Add(MemberIds[M::ElementSize], Src.*_ElementSize);
	EPropertyFlags SaveFlags = Src.PropertyFlags & ~CPF_ComputedFlags;
	Dst.AddEnum(MemberIds[M::PropertyFlags], PropertyFlagsId, SaveFlags);
	Dst.Add(MemberIds[M::RepIndex], Src.RepIndex);
	Dst.AddEnum<uint8>(MemberIds[M::BlueprintReplicationCondition], LifetimeConditionId, (Src.*_BlueprintReplicationCondition).GetIntValue());
#if WITH_METADATA
	using namespace FField_Private;
	if (const TMap<FName, FString>* MetaDataMap = Src.*_MetaDataMap; MetaDataMap && MetaDataMap->Num())
	{
		Dst.Add(MemberIds[M::MetaDataMap], MetaDataMapSerializer.SaveMember(*MetaDataMap, Ctx));
	}
#endif
}

void FPropertyBinding::Load(FProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	using namespace FProperty_Private;
	FMemberLoader Members(Src);
	LoadStruct(&Dst.NamePrivate, Members.GrabStruct());
	Dst.ArrayDim = Members.GrabLeaf().As<int32>();
	Dst.*_ElementSize = Members.GrabLeaf().As<int32>();
	EPropertyFlags LoadFlags = Members.GrabLeaf().As<EPropertyFlags>();
	Dst.PropertyFlags = (LoadFlags & ~CPF_ComputedFlags) | (Dst.PropertyFlags & CPF_ComputedFlags);
	Dst.RepIndex = Members.GrabLeaf().As<uint16>();
	Dst.*_BlueprintReplicationCondition = TEnumAsByte<ELifetimeCondition>(Members.GrabLeaf().AsUnderlyingValue<uint8>());
#if WITH_METADATA
	using namespace FField_Private;
	if (Members.HasMore() && Members.PeekName() == MemberIds[M::MetaDataMap])
	{
		TMap<FName, FString>*& MetaDataMap = Dst.*_MetaDataMap;
		if (!MetaDataMap)
		{
			MetaDataMap = new TMap<FName, FString>();
		}
		MetaDataMapSerializer.LoadMember(*MetaDataMap, Members);
	}
#endif
	Dst.*_Offset_Internal = 0;
	Dst.DestructorLinkNext = nullptr;
	check(!Members.HasMore());
}

FBoolPropertyBinding::FBoolPropertyBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.Property;
	Spec.Members[M::FieldSize] = Specify<uint8>();
	Spec.Members[M::ByteOffset] = Specify<uint8>();
	Spec.Members[M::ByteMask] = Specify<uint8>();
	Spec.Members[M::FieldMask] = Specify<uint8>();
}

void FBoolPropertyBinding::Save(FMemberBuilder& Dst, const FBoolProperty& Src, const FBoolProperty* Default, const FSaveContext& Ctx) const
{
	using namespace FBoolProperty_Private;
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.Property, Ctx);
	Dst.Add(MemberIds[M::FieldSize], Src.*_FieldSize);
	Dst.Add(MemberIds[M::ByteOffset], Src.*_ByteOffset);
	Dst.Add(MemberIds[M::ByteMask], Src.*_ByteMask);
	Dst.Add(MemberIds[M::FieldMask], Src.*_FieldMask);
}

void FBoolPropertyBinding::Load(FBoolProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	using namespace FBoolProperty_Private;
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	Dst.*_FieldSize = Members.GrabLeaf().As<uint8>();
	Dst.*_ByteOffset = Members.GrabLeaf().As<uint8>();
	Dst.*_ByteMask = Members.GrabLeaf().As<uint8>();
	Dst.*_FieldMask = Members.GrabLeaf().As<uint8>();
	check(!Members.HasMore());
}

FStructPropertyBinding::FStructPropertyBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.Property;
	Spec.Members[M::Struct] = GUE.Structs.ObjectPtr;
}

void FStructPropertyBinding::Save(FMemberBuilder& Dst, const FStructProperty& Src, const FStructProperty* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Struct], GUE.Structs.ObjectPtr, SaveStruct(&Src.Struct, GUE.Structs.ObjectPtr, Ctx));
}

void FStructPropertyBinding::Load(FStructProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	LoadStruct(&Dst.Struct, Members.GrabStruct());
	check(!Members.HasMore());
}

FClassPropertyBinding::FClassPropertyBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.ObjectPropertyBase;
	Spec.Members[M::MetaClass] = GUE.Structs.ObjectPtr;
}

void FClassPropertyBinding::Save(FMemberBuilder& Dst, const FClassProperty& Src, const FClassProperty* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.ObjectPropertyBase, Ctx);
	Dst.AddStruct(MemberIds[M::MetaClass], GUE.Structs.ObjectPtr, SaveStruct(&Src.MetaClass, GUE.Structs.ObjectPtr, Ctx));
}

void FClassPropertyBinding::Load(FClassProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	LoadStruct(&Dst.MetaClass, Members.GrabStruct());
	// Todo: AddReferencingProperty requires private header "UObject/LinkerPlaceholderClass.h"
	// #if USE_CIRCULAR_DEPENDENCY_LOAD_DEFERRING
	// 	if (ULinkerPlaceholderClass* PlaceholderClass = Cast<ULinkerPlaceholderClass>(Dst.MetaClass))
	// 	{
	// 		PlaceholderClass->AddReferencingProperty(&Dst);
	// 	}
	// #endif
	check(!Members.HasMore());
}

FInterfacePropertyBinding::FInterfacePropertyBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.Property;
	Spec.Members[M::InterfaceClass] = GUE.Structs.ObjectPtr;
}

void FInterfacePropertyBinding::Save(FMemberBuilder& Dst, const FInterfaceProperty& Src, const FInterfaceProperty* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::InterfaceClass], GUE.Structs.ObjectPtr, SaveStruct(&Src.InterfaceClass, GUE.Structs.ObjectPtr, Ctx));
}

void FInterfacePropertyBinding::Load(FInterfaceProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	LoadStruct(&Dst.InterfaceClass, Members.GrabStruct());
	check(!Members.HasMore());
}

FObjectPropertyBaseBinding::FObjectPropertyBaseBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.Property;
	Spec.Members[M::PropertyClass] = GUE.Structs.ObjectPtr;
}

void FObjectPropertyBaseBinding::Save(FMemberBuilder& Dst, const FObjectPropertyBase& Src, const FObjectPropertyBase* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::PropertyClass], GUE.Structs.ObjectPtr, SaveStruct(&Src.PropertyClass, GUE.Structs.ObjectPtr, Ctx));
}

void FObjectPropertyBaseBinding::Load(FObjectPropertyBase& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	LoadStruct(&Dst.PropertyClass, Members.GrabStruct());
	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FArrayPropertyBinding::FArrayPropertyBinding(FInnerPropertyId InInner)
	: Inner(InInner)
	, MemberSpecs(Inner.Id)
{}

void FArrayPropertyBinding::SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx)
{
	const FArrayProperty& Property = *static_cast<const FArrayProperty*>(Src);
	const FArrayProperty* Default = static_cast<const FArrayProperty*>(Base.Get());
	SaveSuperDelta(Dst, &Property, Base.Super(), GUE.Properties.Property, Ctx);
	// Todo: Replace with new SaveMemberDelta api
	Dst.AddStruct(MemberIds[M::Inner], Inner.Id,
		SaveStructDelta(Property.Inner, FBaseline{Default ? Default->Inner : nullptr}, Inner.Id, Ctx));
}

void FArrayPropertyBinding::LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	check(Method == ECustomLoadMethod::Assign);
	FArrayProperty& Property = *static_cast<FArrayProperty*>(Dst);
	FMemberLoader Members(Src);
	TryLoadSuper(&Property, Members);

	check(!Property.Inner);
	Property.Inner = CastField<FProperty>(FField::Construct(Inner.Name, &Property, FName()));
	LoadStruct(Property.Inner, Members.GrabStruct());

	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FSetPropertyBinding::FSetPropertyBinding(FInnerPropertyId InElement)
	: Element(InElement)
	, MemberSpecs(Element.Id)
{}

void FSetPropertyBinding::SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx)
{
	const FSetProperty& Property = *static_cast<const FSetProperty*>(Src);
	const FSetProperty* Default = static_cast<const FSetProperty*>(Base.Get());
	SaveSuperDelta(Dst, &Property, Base.Super(), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Element], Element.Id,
		SaveStructDelta(Property.ElementProp, FBaseline{Default ? Default->ElementProp : nullptr}, Element.Id, Ctx));
}

void FSetPropertyBinding::LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	check(Method == ECustomLoadMethod::Assign);
	FSetProperty& Property = *static_cast<FSetProperty*>(Dst);
	FMemberLoader Members(Src);
	TryLoadSuper(&Property, Members);

	check(!Property.ElementProp);
	Property.ElementProp = CastField<FProperty>(FField::Construct(Element.Name, &Property, FName()));
	LoadStruct(Property.ElementProp, Members.GrabStruct());

	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FMapPropertyBinding::FMapPropertyBinding(FInnerPropertyId InKey, FInnerPropertyId InValue)
	: Key(InKey)
	, Value(InValue)
	, MemberSpecs(Key.Id, Value.Id)
{}

void FMapPropertyBinding::SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx)
{
	const FMapProperty& Property = *static_cast<const FMapProperty*>(Src);
	const FMapProperty* Default = static_cast<const FMapProperty*>(Base.Get());
	SaveSuperDelta(Dst, &Property, Base.Super(), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Key], Key.Id,
		SaveStructDelta(Property.KeyProp, FBaseline{Default ? Default->KeyProp : nullptr}, Key.Id, Ctx));
	Dst.AddStruct(MemberIds[M::Value], Value.Id,
		SaveStructDelta(Property.ValueProp, FBaseline{Default ? Default->ValueProp : nullptr}, Value.Id, Ctx));
}

void FMapPropertyBinding::LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	check(Method == ECustomLoadMethod::Assign);
	FMapProperty& Property = *static_cast<FMapProperty*>(Dst);
	FMemberLoader Members(Src);
	TryLoadSuper(&Property, Members);

	check(!Property.KeyProp);
	Property.KeyProp = CastField<FProperty>(FField::Construct(Key.Name, &Property, FName()));
	LoadStruct(Property.KeyProp, Members.GrabStruct());

	check(!Property.ValueProp);
	Property.ValueProp = CastField<FProperty>(FField::Construct(Value.Name, &Property, FName()));
	LoadStruct(Property.ValueProp, Members.GrabStruct());

	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FOptionalPropertyBinding::FOptionalPropertyBinding(FInnerPropertyId InValue)
	: Value(InValue)
	, MemberSpecs(Value.Id)
{}

void FOptionalPropertyBinding::SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx)
{
	const FOptionalProperty& Property = *static_cast<const FOptionalProperty*>(Src);
	const FOptionalProperty* Default = static_cast<const FOptionalProperty*>(Base.Get());
	SaveSuperDelta(Dst, &Property, Base.Super(), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Value], Value.Id,
		SaveStructDelta(Property.GetValueProperty(), FBaseline{Default ? Default->GetValueProperty() : nullptr}, Value.Id, Ctx));
}

void FOptionalPropertyBinding::LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	check(Method == ECustomLoadMethod::Assign);
	FOptionalProperty& Property = *static_cast<FOptionalProperty*>(Dst);
	FMemberLoader Members(Src);
	TryLoadSuper(&Property, Members);

	check(!Property.GetValueProperty());
	FProperty* ValueProp = CastField<FProperty>(FField::Construct(Value.Name, &Property, FName()));
	LoadStruct(ValueProp, Members.GrabStruct());
	Property.SetValueProperty(ValueProp);

	check(!Members.HasMore());
}

FBytePropertyBinding::FBytePropertyBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Super = GUE.Properties.Property;
	Spec.Members[M::Enum] = GUE.Structs.ObjectPtr;
}

void FBytePropertyBinding::Save(FMemberBuilder& Dst, const FByteProperty& Src, const FByteProperty* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Enum], GUE.Structs.ObjectPtr, SaveStruct(&Src.Enum, GUE.Structs.ObjectPtr, Ctx));
}

void FBytePropertyBinding::Load(FByteProperty& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	LoadStruct(&Dst.Enum, Members.GrabStruct());
	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

FEnumPropertyBinding::FEnumPropertyBinding(FInnerPropertyId InUnderlying)
	: Underlying(InUnderlying)
	, MemberSpecs(Underlying.Id, GUE.Structs.ObjectPtr)
{}

void FEnumPropertyBinding::SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx)
{
	using namespace FEnumProperty_Private;
	const FEnumProperty& Property = *static_cast<const FEnumProperty*>(Src);
	const FEnumProperty* Default = static_cast<const FEnumProperty*>(Base.Get());
	SaveSuper(Dst, &Property, GUE.Properties.Property, Ctx);
	Dst.AddStruct(MemberIds[M::Underlying], Underlying.Id,
		SaveStructDelta(Property.*_UnderlyingProp, FBaseline{Default ? Default->*_UnderlyingProp : nullptr}, Underlying.Id, Ctx));
	Dst.AddStruct(MemberIds[M::Enum], GUE.Structs.ObjectPtr, SaveStruct(&(Property.*_Enum), GUE.Structs.ObjectPtr, Ctx));
}

void FEnumPropertyBinding::LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	using namespace FEnumProperty_Private;
	check(Method == ECustomLoadMethod::Assign);
	FEnumProperty& Property = *static_cast<FEnumProperty*>(Dst);
	FMemberLoader Members(Src);
	TryLoadSuper(&Property, Members);

	check(!(Property.*_UnderlyingProp));
	Property.*_UnderlyingProp = CastField<FNumericProperty>(FField::Construct(Underlying.Name, &Property, FName()));
	LoadStruct(Property.*_UnderlyingProp, Members.GrabStruct());

	LoadStruct(&(Property.*_Enum), Members.GrabStruct());
	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

UStructBinding::UStructBinding(TPropertySpecifier<NumMembers>& Spec)
{
	Spec.Members[M::SuperStruct] = GUE.Structs.ObjectPtr;
	// Children is an array of UFields, these are always UFunctions
	Spec.Members[M::Children] = DefaultRangeOf(GUE.Structs.ObjectPtr);
	// This UStruct base binding saves and loads the linked list of FProperties as an array.
	// The derived meta classes saves and loads the actual FProperty data as named schema members.
	Spec.Members[M::ChildPropertyClasses] = DefaultRangeOf(GUE.Structs.Name);
}

FTypedRange UStructBinding::SaveChildrenStatic(const UField* Children, int32 Num, const FSaveContext& Ctx)
{
	FBindId Id = GUE.Structs.ObjectPtr;
	FStructRangeSaver Out(Ctx.Scratch, Num);
	for (const UField* Child = Children; Child; Child = Child->Next)
	{
		Out.AddItem(SaveStruct(&Child, Id, Ctx));
	}
	return Out.Finalize(MakeStructRangeSchema(DefaultRangeMax, Id));
}

FTypedRange UStructBinding::SaveChildPropertyClassesStatic(const FField* ChildProperties, int32 Num, const FSaveContext& Ctx)
{
	FBindId Id = GUE.Structs.Name;
	FStructRangeSaver Out(Ctx.Scratch, Num);
	for (const FField* Child = ChildProperties; Child; Child = Child->Next)
	{
		FName ClassName = Child->GetClass()->GetFName();
		Out.AddItem(SaveStruct(&ClassName, Id, Ctx));
	}
	return Out.Finalize(MakeStructRangeSchema(DefaultRangeMax, Id));
}

void UStructBinding::Save(FMemberBuilder& Dst, const UStruct& Src, const UStruct*, const FSaveContext& Ctx) const
{
	Dst.AddStruct(MemberIds[M::SuperStruct], GUE.Structs.ObjectPtr, SaveStruct(&(Src.*GSuperStruct), GUE.Structs.ObjectPtr, Ctx));
	if (Src.Children)
	{
		int32 Num = 0;
		for (const UField* Child = Src.Children; Child; Child = Child->Next, ++Num);

		Dst.AddRange(MemberIds[M::Children], SaveChildrenStatic(Src.Children, Num, Ctx));
	}
	if (Src.ChildProperties)
	{
		int32 Num = 0;
		for (const FField* Child = Src.ChildProperties; Child; Child = Child->Next, ++Num);

		Dst.AddRange(MemberIds[M::ChildPropertyClasses], SaveChildPropertyClassesStatic(Src.ChildProperties, Num, Ctx));
	}
}

void UStructBinding::LoadChildrenStatic(TObjectPtr<UField>& Children, FStructRangeLoadView Src)
{
	Children = nullptr;
	UField* Previous = nullptr;
	for (FStructLoadView SrcIt : Src)
	{
		TObjectPtr<UField> Current;
		LoadStruct(&Current, SrcIt);
		if (Current)
		{
			if (!Children)
			{
				Children = Current;
			}
			if (Previous)
			{
				Previous->Next = Current;
			}
			Previous = Current;
		}
	}
	if (Previous)
	{
		Previous->Next = nullptr;
	}
}

void UStructBinding::LoadChildPropertyClassesStatic(UStruct& Dst, FStructRangeLoadView Src)
{
	Dst.ChildProperties = nullptr;
	FField* Previous = nullptr;
	for (FStructLoadView SrcIt : Src)
	{
		FName PropertyTypeName;
		LoadStruct(&PropertyTypeName, SrcIt);
		FField* Current = FField::Construct(PropertyTypeName, &Dst, NAME_None);
		check(Current);
		if (!Dst.ChildProperties)
		{
			Dst.ChildProperties = Current;
		}
		if (Previous)
		{
			Previous->Next = Current;
		}
		Previous = Current;
	}
	if (Previous)
	{
		Previous->Next = nullptr;
	}
}

void UStructBinding::Load(UStruct& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	using namespace UClass_Private;

	FMemberLoader Members(Src);
	LoadStruct(&(Dst.*GSuperStruct), Members.GrabStruct());
#if USTRUCT_FAST_ISCHILDOF_IMPL == USTRUCT_ISCHILDOF_STRUCTARRAY
	((FStructBaseChain*)&Dst)->ReinitializeBaseChainArray();
#endif
	if (Members.HasMore())
	{
		check(Members.PeekKind() == EMemberKind::Range);
		if (Members.PeekName() == MemberIds[M::Children])
		{
			LoadChildrenStatic(Dst.Children, Members.GrabRange().AsStructs());
		}
	}
	if (Members.HasMore())
	{
		check(Members.PeekKind() == EMemberKind::Range);
		check(Members.PeekName() == MemberIds[M::ChildPropertyClasses]);
		LoadChildPropertyClassesStatic(Dst, Members.GrabRange().AsStructs());
	}
	// UStruct::Serialize first serializes all FProperties, then calls link for all types but UClasses.
	// This base custom binding does not load the FProperties (only their types for constructing them),
	// so it always delegates the responsibility to call Link to the derived meta classes.
	check(!Members.HasMore());
}

UClassBinding::UClassBinding(TPropertySpecifier<NumMembers>& Spec)
: ClassFlagsId(GetEnumId<Ids, EClassFlags>())
, ImplementedInterfaceId(GetStructDualId<Ids, FImplementedInterface>())
{
	Spec.Super = GUE.Structs.Struct;
	Spec.Members[M::ClassFlags] = Specify<EClassFlags>(ClassFlagsId);
	Spec.Members[M::ClassWithin] = GUE.Structs.ObjectPtr;
	Spec.Members[M::ClassConfigName] = GUE.Structs.Name;
#if WITH_EDITORONLY_DATA
	Spec.Members[M::ClassGeneratedBy] = GUE.Structs.ObjectPtr;
#endif
	Spec.Members[M::Interfaces] = DefaultRangeOf(ImplementedInterfaceId);
}

FTypedRange UClassBinding::SaveInterfacesStatic(FBindId Id, TConstArrayView<FImplementedInterface> Interfaces, const FSaveContext& Ctx)
{
	FStructRangeSaver Out(Ctx.Scratch, Interfaces.Num());
	for (const FImplementedInterface& Interface : Interfaces)
	{
		Out.AddItem(SaveStruct(&Interface, Id, Ctx));
	}
	return Out.Finalize(MakeStructRangeSchema(DefaultRangeMax, Id));
}

void UClassBinding::LoadInterfacesStatic(TArray<FImplementedInterface>& Interfaces, FStructRangeLoadView Src)
{
	Interfaces.SetNum(static_cast<int32>(Src.Num()));
	FImplementedInterface* DstIt = Interfaces.GetData();
	for (FStructLoadView SrcIt : Src)
	{
		LoadStruct(DstIt++, SrcIt);
	}
}

void UClassBinding::Save(FMemberBuilder& Dst, const UClass& Src, const UClass* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Structs.Struct, Ctx);
	EClassFlags SavedClassFlags = Src.ClassFlags & ~CLASS_ShouldNeverBeLoaded;
	Dst.AddEnum(MemberIds[M::ClassFlags], ClassFlagsId, SavedClassFlags);
	Dst.AddStruct(MemberIds[M::ClassWithin], GUE.Structs.ObjectPtr, SaveStruct(&Src.ClassWithin, GUE.Structs.ObjectPtr, Ctx));
	Dst.AddStruct(MemberIds[M::ClassConfigName], GUE.Structs.Name, SaveStruct(&Src.ClassConfigName, GUE.Structs.Name, Ctx));
#if WITH_EDITORONLY_DATA
	Dst.AddStruct(MemberIds[M::ClassGeneratedBy], GUE.Structs.ObjectPtr, SaveStruct(&Src.ClassGeneratedBy, GUE.Structs.ObjectPtr, Ctx));
#endif
	if (Src.Interfaces.Num())
	{
		Dst.AddRange(MemberIds[M::Interfaces], SaveInterfacesStatic(ImplementedInterfaceId, Src.Interfaces, Ctx));
	}
}

void UClassBinding::Load(UClass& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);

	::UE::Private::Serialization::UnhashObject(&Dst);
	TryLoadSuper(&Dst, Members);
	::UE::Private::Serialization::HashObject(&Dst);

	// UClass::Serialize calls Super::Serialize here to serialize all FProperties without yet calling Link

	EClassFlags LoadedClassFlags = Members.GrabLeaf().As<EClassFlags>();
	Dst.ClassFlags = LoadedClassFlags & ~CLASS_ShouldNeverBeLoaded;
	LoadStruct(&Dst.ClassWithin, Members.GrabStruct());
	LoadStruct(&Dst.ClassConfigName, Members.GrabStruct());
#if WITH_EDITORONLY_DATA
	LoadStruct(&Dst.ClassGeneratedBy, Members.GrabStruct());
#endif

	// Generate the FuncMap on load, it is only depending on the already loaded UFunction children,
	// and it is not dependent on the not-yet-loaded FProperties.
	// In the legacy system the FuncMap is explicitly serialized before the class flags.
	for (UField* Child = Dst.Children; Child; Child = Child->Next)
	{
		UFunction* Function = CastChecked<UFunction>(Child);
		Dst.AddFunctionToFunctionMap(Function, Function->GetFName());
	}

	// UClass::Serialize calls Link here AFTER serializing all FProperties and class flags,
	// but BEFORE serializing the Interfaces and ClassDefaultObject.
	// This base custom binding does not load the FProperties (only their types for constructing them),
	// so it always delegates the responsibility to call Link to the derived meta classes.

	// Don't save and load ClassDefaultObject from this base custom binding,
	// it must be loaded explicitly after Link has been called, which happens right after
	// loading FProperties in the meta binding that derives from UClass.

	// Todo: Since VER_UE4_UCLASS_SERIALIZE_INTERFACES_AFTER_LINKING UClass::Serialize very explicitly 
	// serializes the interfaces AFTER calling Link.
	// Loading them here in the base custom binding will take place before the derived meta binding calls Link!!!
	if (Members.HasMore())
	{
		check(Members.PeekKind() == EMemberKind::Range);
		if (Members.PeekName() == MemberIds[M::Interfaces])
		{
			LoadInterfacesStatic(Dst.Interfaces, Members.GrabRange().AsStructs());
		}
	}
	
	// Todo: Since VER_UE4_ADD_COOKED_TO_UCLASS the legacy system serializes a cooked bool,
	// this should already be known on the package level.
	Dst.bCooked = false;
}

UFunctionBinding::UFunctionBinding(TPropertySpecifier<NumMembers>& Spec)
: FunctionFlagsId(GetEnumId<Ids, EFunctionFlags>())
{
	Spec.Super = GUE.Structs.Struct;
	Spec.Members[M::FunctionFlags] = Specify<EFunctionFlags>(FunctionFlagsId);
	Spec.Members[M::EventGraphFunction] = GUE.Structs.ObjectPtr;
	Spec.Members[M::EventGraphCallOffset] = Specify<int32>();
}

void UFunctionBinding::Save(FMemberBuilder& Dst, const UFunction& Src, const UFunction* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Structs.Struct, Ctx);
	Dst.AddEnum(MemberIds[M::FunctionFlags], FunctionFlagsId, Src.FunctionFlags);
	Dst.AddStruct(MemberIds[M::EventGraphFunction], GUE.Structs.ObjectPtr, SaveStruct(&Src.EventGraphFunction, GUE.Structs.ObjectPtr, Ctx));
	Dst.Add(MemberIds[M::EventGraphCallOffset], Src.EventGraphCallOffset);
}

void UFunctionBinding::Load(UFunction& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	Dst.FunctionFlags = Members.GrabLeaf().As<EFunctionFlags>();
	LoadStruct(&Dst.EventGraphFunction, Members.GrabStruct());
	Dst.EventGraphCallOffset = Members.GrabLeaf().As<int32>();
	// Link is called from the derived meta class.
	check(!Members.HasMore());
}

UScriptStructBinding::UScriptStructBinding(TPropertySpecifier<NumMembers>& Spec)
: StructFlagsId(GetEnumId<Ids, EStructFlags>())
{
	Spec.Super = GUE.Structs.Struct;
	Spec.Members[M::StructFlags] = Specify<EStructFlags>(StructFlagsId);
}

void UScriptStructBinding::Save(FMemberBuilder& Dst, const UScriptStruct& Src, const UScriptStruct* Default, const FSaveContext& Ctx) const
{
	SaveSuperDelta(Dst, &Src, FBaseline(Default), GUE.Structs.Struct, Ctx);
	EStructFlags SavedStructFlags = EStructFlags(Src.StructFlags & ~STRUCT_ComputedFlags);
	Dst.AddEnum(MemberIds[M::StructFlags], StructFlagsId, SavedStructFlags);
}

void UScriptStructBinding::Load(UScriptStruct& Dst, FStructLoadView Src, ECustomLoadMethod Method) const
{
	FMemberLoader Members(Src);
	TryLoadSuper(&Dst, Members);
	EStructFlags LoadedStructFlags = Members.GrabLeaf().As<EStructFlags>();
	Dst.StructFlags = EStructFlags((LoadedStructFlags & ~STRUCT_ComputedFlags) | (Dst.StructFlags & STRUCT_ComputedFlags));
	// Link is called from the derived meta class.
	check(!Members.HasMore());
}

////////////////////////////////////////////////////////////////////////////////////////////////

static bool IsNativeOrTransientStruct(const UStruct* Struct)
{
	check(!Struct->HasAnyFlags(RF_MarkAsNative));
	if (Struct->HasAnyCastFlags(CASTCLASS_UClass))
	{
		EClassFlags Flags = static_cast<const UClass*>(Struct)->ClassFlags;
		if (Flags & (CLASS_Native))
		{
			return true;
		}
	}
	else if (Struct->HasAnyCastFlags(CASTCLASS_UScriptStruct))
	{
		EStructFlags Flags = static_cast<const UScriptStruct*>(Struct)->StructFlags;
		if (Flags & (STRUCT_NoExport | STRUCT_Native))
		{
			return true;
		}
	}
	else if (Struct->HasAnyCastFlags(CASTCLASS_UFunction))
	{
		EFunctionFlags Flags = static_cast<const UFunction*>(Struct)->FunctionFlags;
		if (Flags & (FUNC_Native))
		{
			return true;
		}
	}
	const UPackage* Package = Struct->GetPackage();
	if (Package->HasAnyPackageFlags(PKG_CompiledIn))
	{
		return true;
	}
	if (Package == GetTransientPackage())
	{
		return true;
	}
	return false;
}

struct FFieldBindings
{
	FDualStructId Bind(const FField* Property);
	void BindFromSchema(FDualStructId Id);

private:
	FDualStructId BindEnum(FInnerPropertyId Underlying);
	FDualStructId BindArray(FInnerPropertyId Inner);
	FDualStructId BindSet(FInnerPropertyId Element);
	FDualStructId BindMap(FInnerPropertyId Key, FInnerPropertyId Value);
	FDualStructId BindOptional(FInnerPropertyId Value);

	TMap<FDualStructId, FDualStructId> EnumBindings;
	TMap<FDualStructId, FDualStructId> ArrayBindings;
	TMap<FDualStructId, FDualStructId> SetBindings;
	TMap<uint64, FDualStructId> MapBindings;
	TMap<FDualStructId, FDualStructId> OptionalBindings;
	TArray<TUniquePtr<FProperty>> DefaultProperties;
};
static FFieldBindings GCachedBindings;

FDualStructId FFieldBindings::BindEnum(FInnerPropertyId Underlying)
{
	if (const FDualStructId* Cached = EnumBindings.Find(Underlying.Id))
	{
		return *Cached;
	}

	// Todo: Ownership / memory leak
	FEnumPropertyBinding& Binding = *new FEnumPropertyBinding(Underlying);
	FDualStructId ParametricId = MakeParametricId(GUE.Properties.EnumProperty, {&Underlying, 1});

	using namespace FEnumProperty_Private;
	TUniquePtr<FEnumProperty> DefaultProp(new FEnumProperty(FFieldVariant{}, FName{}));
	(*DefaultProp).*_UnderlyingProp = CastField<FNumericProperty>(FField::Construct(Underlying.Name, DefaultProp.Get(), FName{}));

	GUE.Customs.BindStruct(ParametricId, Binding,
		{ ParametricId, GUE.Properties.Property, 0, EMemberPresence::AllowSparse, Binding.MemberIds, Binding.MemberSpecs }, {});
	GUE.Defaults.BindStatic(ParametricId, DefaultProp.Get());
	DefaultProperties.Emplace(DefaultProp.Release());
	EnumBindings.Add(Underlying.Id, ParametricId);
	return ParametricId;
}

FDualStructId FFieldBindings::BindArray(FInnerPropertyId Inner)
{
	if (const FDualStructId* Cached = ArrayBindings.Find(Inner.Id))
	{
		return *Cached;
	}

	// Todo: Ownership / memory leak
	FArrayPropertyBinding& Binding = *new FArrayPropertyBinding(Inner);
	FDualStructId ParametricId = MakeParametricId(GUE.Properties.ArrayProperty, {&Inner, 1});

	TUniquePtr<FArrayProperty> DefaultProp(new FArrayProperty(FFieldVariant{}, FName{}));
	DefaultProp->Inner = CastField<FProperty>(FField::Construct(Inner.Name, DefaultProp.Get(), FName{}));

	GUE.Customs.BindStruct(ParametricId, Binding,
		{ ParametricId, GUE.Properties.Property, 0, EMemberPresence::AllowSparse, Binding.MemberIds, Binding.MemberSpecs }, {});
	GUE.Defaults.BindStatic(ParametricId, DefaultProp.Get());
	DefaultProperties.Emplace(DefaultProp.Release());
	ArrayBindings.Add(Inner.Id, ParametricId);
	return ParametricId;
}

FDualStructId FFieldBindings::BindSet(FInnerPropertyId Element)
{
	if (const FDualStructId* Cached = SetBindings.Find(Element.Id))
	{
		return *Cached;
	}

	// Todo: Ownership / memory leak
	FSetPropertyBinding& Binding = *new FSetPropertyBinding(Element);
	FDualStructId ParametricId = MakeParametricId(GUE.Properties.SetProperty, {&Element, 1});

	TUniquePtr<FSetProperty> DefaultProp(new FSetProperty(FFieldVariant{}, FName{}));
	DefaultProp->ElementProp = CastField<FProperty>(FField::Construct(Element.Name, DefaultProp.Get(), FName{}));

	GUE.Customs.BindStruct(ParametricId, Binding,
		{ ParametricId, GUE.Properties.Property, 0, EMemberPresence::AllowSparse, Binding.MemberIds, Binding.MemberSpecs }, {});
	GUE.Defaults.BindStatic(ParametricId, DefaultProp.Get());
	DefaultProperties.Emplace(DefaultProp.Release());
	SetBindings.Add(Element.Id, ParametricId);
	return ParametricId;
}

FDualStructId FFieldBindings::BindMap(FInnerPropertyId Key, FInnerPropertyId Value)
{
	uint64 CacheKey = (static_cast<uint64>(FStructId(Key.Id).Idx) << 32) | FStructId(Value.Id).Idx;
	if (const FDualStructId* Cached = MapBindings.Find(CacheKey))
	{
		return *Cached;
	}

	// Todo: Ownership / memory leak
	FMapPropertyBinding& Binding = *new FMapPropertyBinding(Key, Value);
	FDualStructId ParametricId = MakeParametricId(GUE.Properties.MapProperty, {Key, Value});

	TUniquePtr<FMapProperty> DefaultProp(new FMapProperty(FFieldVariant{}, FName{}));
	DefaultProp->KeyProp = CastField<FProperty>(FField::Construct(Key.Name, DefaultProp.Get(), FName{}));
	DefaultProp->ValueProp = CastField<FProperty>(FField::Construct(Value.Name, DefaultProp.Get(), FName{}));

	GUE.Customs.BindStruct(ParametricId, Binding,
		{ ParametricId, GUE.Properties.Property, 0, EMemberPresence::AllowSparse, Binding.MemberIds, Binding.MemberSpecs }, {});
	GUE.Defaults.BindStatic(ParametricId, DefaultProp.Get());
	DefaultProperties.Emplace(DefaultProp.Release());
	MapBindings.Add(CacheKey, ParametricId);
	return ParametricId;
}

FDualStructId FFieldBindings::BindOptional(FInnerPropertyId Value)
{
	if (const FDualStructId* Cached = OptionalBindings.Find(Value.Id))
	{
		return *Cached;
	}

	// Todo: Ownership / memory leak
	FOptionalPropertyBinding& Binding = *new FOptionalPropertyBinding(Value);
	FDualStructId ParametricId = MakeParametricId(GUE.Properties.OptionalProperty, {&Value, 1});

	TUniquePtr<FOptionalProperty> DefaultProp(new FOptionalProperty(FFieldVariant{}, FName{}));
	DefaultProp->SetValueProperty(CastField<FProperty>(FField::Construct(Value.Name, DefaultProp.Get(), FName{})));

	GUE.Customs.BindStruct(ParametricId, Binding,
		{ ParametricId, GUE.Properties.Property, 0, EMemberPresence::AllowSparse, Binding.MemberIds, Binding.MemberSpecs }, {});
	GUE.Defaults.BindStatic(ParametricId, DefaultProp.Get());
	DefaultProperties.Emplace(DefaultProp.Release());
	OptionalBindings.Add(Value.Id, ParametricId);
	return ParametricId;
}

FDualStructId FFieldBindings::Bind(const FField* Property)
{
	uint64 Flags = Property->GetCastFlags();
	if (HasAny<ParametricMask>(Flags))
	{
		if (HasAny<CASTCLASS_FEnumProperty>(Flags))
		{
			using namespace FEnumProperty_Private;
			const FEnumProperty* EnumProp = static_cast<const FEnumProperty*>(Property);
			return BindEnum(MakeInnerProperty(EnumProp->*_UnderlyingProp));
		}
		if (HasAny<CASTCLASS_FArrayProperty>(Flags))
		{
			const FArrayProperty* ArrayProp = static_cast<const FArrayProperty*>(Property);
			FDualStructId InnerId = Bind(ArrayProp->Inner); // Array properties can be nested
			return BindArray(MakeInnerProperty(ArrayProp->Inner, InnerId));
		}
		if (HasAny<CASTCLASS_FSetProperty>(Flags))
		{
			const FSetProperty* SetProp = static_cast<const FSetProperty*>(Property);
			return BindSet(MakeInnerProperty(SetProp->ElementProp));
		}
		if (HasAny<CASTCLASS_FMapProperty>(Flags))
		{
			const FMapProperty* MapProp = static_cast<const FMapProperty*>(Property);
			return BindMap(MakeInnerProperty(MapProp->KeyProp), MakeInnerProperty(MapProp->ValueProp));
		}
		checkSlow(HasAny<CASTCLASS_FOptionalProperty>(Flags));
		{
			const FOptionalProperty* OptProp = static_cast<const FOptionalProperty*>(Property);
			return BindOptional(MakeInnerProperty(OptProp->GetValueProperty()));
		}
	}
	return GetPrimitivePropertyBindId(Property);
}

void FFieldBindings::BindFromSchema(FDualStructId Id)
{
	if (GUE.Customs.FindStruct(Id))
	{
		return;
	}

	const FType Type = GUE.Names.Resolve(Id);
	check(Type.Name.IsParametric());

	const FParametricTypeView ParametricType = GUE.Names.Resolve(Type.Name.AsParametric());
	check(ParametricType.Name);
	const TConstArrayView<FType> ParameterTypes(ParametricType.GetParameters());

	const FDualStructId ContainerId(GUE.Names.IndexStruct({ Type.Scope, FTypenameId(ParametricType.Name.Get()) }));
	if (ContainerId == GUE.Properties.ArrayProperty)
	{
		check(ParameterTypes.Num() == 1);
		
		// FParametricTypeView::Parameters is invalidated by later MakeParametricType (Index) calls,
		// so copy the parameter type out before binding anything.
		const FType ParameterType = ParameterTypes[0];
		BindFromSchema(FDualStructId(GUE.Names.IndexStruct(ParameterType))); // Array properties can be nested
		BindArray(MakeInnerProperty(ParameterType));
	}
	else if (ContainerId == GUE.Properties.SetProperty)
	{
		check(ParameterTypes.Num() == 1);
		BindSet(MakeInnerProperty(ParameterTypes[0]));
	}
	else if (ContainerId == GUE.Properties.MapProperty)
	{
		check(ParameterTypes.Num() == 2);
		BindMap(MakeInnerProperty(ParameterTypes[0]), MakeInnerProperty(ParameterTypes[1]));
	}
	else if (ContainerId == GUE.Properties.OptionalProperty)
	{
		check(ParameterTypes.Num() == 1);
		BindOptional(MakeInnerProperty(ParameterTypes[0]));
	}
	else if (ContainerId == GUE.Properties.EnumProperty)
	{
		check(ParameterTypes.Num() == 1);
		BindEnum(MakeInnerProperty(ParameterTypes[0]));
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////

struct FStructBindingMeta final : ICustomBinding
{
	explicit FStructBindingMeta(FBindId InSuper, TConstArrayView<FMemberId> InMemberIds, TConstArrayView<FBindId> InBindIds)
	: Super(InSuper)
	, MemberIds(InMemberIds)
	, BindIds(InBindIds)
	{
	}

	virtual void SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx) override
	{
		Save(Dst, *static_cast<const UStruct*>(Src), Base, Ctx);
	}

	virtual void LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const override
	{
		check(Method == ECustomLoadMethod::Assign);
		Load(*static_cast<UStruct*>(Dst), Src);
	}

	virtual bool DiffCustom(const void* A, const void* B, const FBindContext&) const override
	{
		return A != B;
	}

	void Save(FMemberBuilder& Dst, const UStruct& Src, FBaseline Base, const FSaveContext& Ctx) const
	{
		SaveSuperDelta(Dst, &Src, Base.Super(), Super, Ctx);
		using namespace UClass_Private;
		if (Src.ChildProperties)
		{
			const FMemberId* MemberId = &MemberIds[0];
			uint32 Idx = 0;
			for (const FField* Child = Src.ChildProperties; Child; Child = Child->Next, ++Idx)
			{
				Dst.AddStruct(*MemberId++, BindIds[Idx], SaveStruct(Child, BindIds[Idx], Ctx));
			}
		}
	}

	void Load(UStruct& Dst, FStructLoadView Src) const
	{
		FMemberLoader Members(Src);
		// First load the custom base binding members which will construct the FProperties,
		// then load the named and typed meta properties into them
		TryLoadSuper(&Dst, Members);

		const int32 NumChildren = MemberIds.Num();

		FField* Child = Dst.ChildProperties;
		for (int32 I = 0; I < NumChildren; ++I)
		{
			check(Child);
			check(Members.HasMore());
			LoadStruct(Child, Members.GrabStruct());
			Child = Child->Next;
		}
		
		check(!Members.HasMore());
	}

	FBindId Super;
	TArray<FMemberId> MemberIds;
	TArray<FBindId> BindIds;
};

enum class EStructDefaultInstanceKind : uint8 { None, UserDefinedStruct, Class };

struct FUserDefinedStructDefaultInstanceBinding : ICustomBinding
{
	const FDualStructId StructId;

	explicit FUserDefinedStructDefaultInstanceBinding(const UUserDefinedStruct* Struct)
		: StructId(GUE.DynamicIds.GetStruct(Struct))
	{}

	FStructDeclarationPtr Declare(FBindId DefaultInstanceId)
	{
		return PlainProps::Declare(FSoleMemberSpec(LowerCast(DefaultInstanceId), GUE.Members.DefaultStructInstance, FMemberSpec(StructId)));
	}

	virtual void SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx) override
	{
		const UUserDefinedStruct* UserDefinedStruct = static_cast<const UUserDefinedStruct*>(Src);
		if (!ensure(UserDefinedStruct->Status == UDSS_UpToDate))
		{
			return;
		}
		
		const uint8* DefaultInstance = UserDefinedStruct->GetDefaultInstance();
		check(DefaultInstance);
		Dst.AddStruct(GUE.Members.DefaultStructInstance, StructId, SaveStruct(DefaultInstance, StructId, Ctx));
	}

	virtual void LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const override
	{
		UUserDefinedStruct* UserDefinedStruct = static_cast<UUserDefinedStruct*>(Dst);
		if (!ensure(UserDefinedStruct->Status == UDSS_UpToDate))
		{
			return;
		}

		using namespace UUserDefinedStruct_Private;
		check(Method == ECustomLoadMethod::Assign);
		FMemberLoader Members(Src);
		check(Members.PeekName() == GUE.Members.DefaultStructInstance);

		FUserStructOnScopeIgnoreDefaults& DefaultInstance = (*UserDefinedStruct).*_DefaultStructInstance;
		check(!DefaultInstance.IsValid());
		DefaultInstance.Recreate(UserDefinedStruct);
		check(DefaultInstance.IsValid());
		LoadStruct(DefaultInstance.GetStructMemory(), Members.GrabStruct());

		UserDefinedStruct->UpdateStructFlags();
#if WITH_EDITOR
		if (UserDefinedStruct->EditorData)
		{
			if (UUserDefinedStructEditorDataBase* UserDefinedStructEditorData = Cast<UUserDefinedStructEditorDataBase>(UserDefinedStruct->EditorData))
			{
				UserDefinedStructEditorData->ReinitializeDefaultInstance();
			}
		}
#endif
		const FBindId BindId = GUE.Names.IndexBindId(IndexStruct(UserDefinedStruct));
		BindStructDefaults(BindId, UserDefinedStruct);
	}

	virtual bool DiffCustom(const void* A, const void* B, const FBindContext&) const override
	{
		return A != B;
	}
};

struct FClassDefaultInstanceBinding final : ICustomBinding
{
	FStructDeclarationPtr Declare(FBindId DefaultInstanceId)
	{
		return PlainProps::Declare(FSoleMemberSpec(LowerCast(DefaultInstanceId), GUE.Members.ClassDefaultObject, FMemberSpec(GUE.Structs.ObjectPtr)));
	}

	virtual void SaveCustom(FMemberBuilder& Dst, const void* Src, FBaseline Base, const FSaveContext& Ctx) override
	{
		using namespace UClass_Private;
		const UClass* Class = static_cast<const UClass*>(Src);
		Dst.AddStruct(GUE.Members.ClassDefaultObject, GUE.Structs.ObjectPtr, SaveStruct(&((*Class).*_ClassDefaultObject), GUE.Structs.ObjectPtr, Ctx));
	}

	virtual void LoadCustom(void* Dst, FStructLoadView Src, ECustomLoadMethod Method) const override
	{
		check(Method == ECustomLoadMethod::Assign);
		FMemberLoader Members(Src);
		check(Members.PeekName() == GUE.Members.ClassDefaultObject);

		using namespace UClass_Private;
		UClass* Class = static_cast<UClass*>(Dst);
		LoadStruct(&((*Class).*_ClassDefaultObject), Members.GrabStruct());
	}

	virtual bool DiffCustom(const void* A, const void* B, const FBindContext&) const override
	{
		return A != B;
	}
};

// Allocates a struct meta binding from an UStruct instance
class FStructFieldBinder
{
public:
	explicit FStructFieldBinder(FBindId Id, FFieldBindings& InCachedBindings = GCachedBindings)
	: CachedBindings(InCachedBindings)
	, Owner(Id)
	{
	}

	void DeclareAndBind(const UStruct* Struct)
	{
		FDualStructId Super = GetSuper(Struct);
		BindAllMembers(Struct);
		FStructDeclarationPtr Declaration = Declare(Super);
		// Todo: Ownership / memory leak
		ICustomBinding* Leak = new FStructBindingMeta(Super, Names, Members);
		GUE.Customs.BindStruct(Owner, *Leak, FStructDeclarationPtr(Declaration), {});
	}

	FDualStructId GetSuper(const UStruct* Struct)
	{
		if (Struct->HasAnyCastFlags(CASTCLASS_UFunction))
		{
			return GUE.Structs.Function;
		}
		else if (Struct->HasAnyCastFlags(CASTCLASS_UClass))
		{
			FType Type = IndexStruct(Struct->GetClass());
			return FDualStructId(GUE.Names.IndexDeclId(Type)); // e.g. UBlueprintGeneratedClass
		}
		else if (Struct->HasAnyCastFlags(CASTCLASS_UScriptStruct))
		{
			if (Struct->IsA<UUserDefinedStruct>())
			{
				return GUE.Structs.UserDefinedStruct; // Schema based super
			}
			return GUE.Structs.ScriptStruct;
		}
		return GUE.Structs.Struct;
	}

	void BindAllMembers(const UStruct* Struct)
	{
		for (const FField* Child = Struct->ChildProperties; Child; Child = Child->Next)
		{
			BindMember(static_cast<const FProperty*>(Child));
		}
	}

	void BindMember(const FProperty* Property)
	{
		FDualStructId Id = CachedBindings.Bind(Property);
		Members.Emplace(Id);
		Specs.Emplace(Id);
		Names.Emplace(GUE.Names.NameMember(Property->GetFName()));
	}

	FStructDeclarationPtr Declare(FDeclId Super) const
	{
		return PlainProps::Declare({LowerCast(Owner), Super, 0, EMemberPresence::AllowSparse, Names, {Specs}});
	}

private:
	FFieldBindings&									CachedBindings;
	const FBindId									Owner;

	TArray<FMemberId, TInlineAllocator<64>>			Names;
	TArray<FBindId, TInlineAllocator<64>>			Members;
	TArray<FMemberSpec, TInlineAllocator<64>>		Specs;
};

// Allocates a struct meta binding from a load batch and a schema id
class FSchemaFieldBinder
{
public:
	explicit FSchemaFieldBinder(FBindId InOwner, FFieldBindings& InCachedBindings = GCachedBindings)
	: CachedBindings(InCachedBindings)
	, Owner(InOwner)
	{
	}

	void DeclareAndBind(FStructSchemaHandle Struct, TConstArrayView<FStructId> RuntimeIds)
	{
		UE_LOGFMT(LogPlainPropsUObject, Log, " Binding meta schema {MetaId} from disk", GUE.Debug.Print(Owner));
		FSchemaVisitor Visitor(Struct);

		// Get the declared super
		FOptionalStructSchemaHandle SuperHandle = Visitor.GetDeclSuper();
		check(SuperHandle);
		FDualStructId Super(RuntimeIds[SuperHandle.Id.Get().Idx]);

		// Skip the used/reused super member
		check(Visitor.HasSuper());
		(void)Visitor.GrabMember();

		// Grab all struct members
		while (Visitor.HasMore())
		{
			FMemberId Name = Visitor.PeekName().Get();
			checkf(Visitor.PeekKind() == EMemberKind::Struct, TEXT("%s"), *GUE.Debug.Print(Owner));
			FOptionalStructSchemaHandle MemberStruct = Visitor.GrabStruct();
			checkf(MemberStruct, TEXT("Dynamic struct member in %s"), *GUE.Debug.Print(Owner));

			FDualStructId Id(RuntimeIds[MemberStruct.Id.Get().Idx]);
			CachedBindings.BindFromSchema(Id);
			Members.Emplace(Id);
			Specs.Emplace(Id);
			Names.Emplace(Name);
		}

		FStructDeclarationPtr Declaration = Declare(Super);
		// Todo: Ownership / memory leak
		ICustomBinding* Leak = new FStructBindingMeta(Super, Names, Members);
		GUE.Customs.BindStruct(Owner, *Leak, FStructDeclarationPtr(Declaration), {});
	}

private:
	FStructDeclarationPtr Declare(FDeclId Super) const
	{
		return PlainProps::Declare({LowerCast(Owner), Super, 0, EMemberPresence::AllowSparse, Names, {Specs}});
	}

	FFieldBindings&									CachedBindings;
	const FBindId									Owner;

	TArray<FMemberId, TInlineAllocator<64>>			Names;
	TArray<FBindId, TInlineAllocator<64>>			Members;
	TArray<FMemberSpec, TInlineAllocator<64>>		Specs;
};

static EStructDefaultInstanceKind GetStructDefaultInstanceKind(const UStruct* Struct)
{
	if (const UUserDefinedStruct* UDS = Cast<UUserDefinedStruct>(Struct))
	{
		return EStructDefaultInstanceKind::UserDefinedStruct;
	}
	else if (const UClass* Class = Cast<UClass>(Struct))
	{
		return EStructDefaultInstanceKind::Class;
	}
	return EStructDefaultInstanceKind::None;
}

bool HasStructDefaultInstance(const UStruct* Struct)
{
	return GetStructDefaultInstanceKind(Struct) != EStructDefaultInstanceKind::None;
}

void BindStructDefaultInstance(const UStruct* Struct)
{
	const FBindId DefaultInstanceId = GUE.Names.IndexBindId(IndexStructDefaultInstance(Struct));
	if (GUE.Customs.FindStruct(DefaultInstanceId))
	{
		return;
	}

	switch (GetStructDefaultInstanceKind(Struct))
	{
	case EStructDefaultInstanceKind::Class:
		{
			static FClassDefaultInstanceBinding ClassDefaultInstanceBinding;
			GUE.Customs.BindStruct(DefaultInstanceId, ClassDefaultInstanceBinding, ClassDefaultInstanceBinding.Declare(DefaultInstanceId), {});
		}
		break;
	case EStructDefaultInstanceKind::UserDefinedStruct:
		{
			// Todo: Ownership / memory leak
			FUserDefinedStructDefaultInstanceBinding* Leak = new FUserDefinedStructDefaultInstanceBinding(Cast<UUserDefinedStruct>(Struct));
			GUE.Customs.BindStruct(DefaultInstanceId, *Leak, Leak->Declare(DefaultInstanceId), {});
		}
		break;
	default:
		break;
	}
}

void BindStructMeta(FBindId Id, const UStruct* Struct)
{
	if (GUE.Customs.FindStruct(Id))
	{
		return;
	}
	if (!IsNativeOrTransientStruct(Struct))
	{
		FStructFieldBinder Binder(Id);
		Binder.DeclareAndBind(Struct);
		BindStructDefaultInstance(Struct);
	}
}

void BindStructMeta(FBindId Id, FStructSchemaHandle Struct, TConstArrayView<FStructId> RuntimeIds)
{
	if (GUE.Customs.FindStruct(Id))
	{
		return;
	}
	FSchemaFieldBinder Binder(Id);
	Binder.DeclareAndBind(Struct, RuntimeIds);
}

} // namespace PlainProps::UE

////////////////////////////////////////////////////////////////////////////////////////////////
