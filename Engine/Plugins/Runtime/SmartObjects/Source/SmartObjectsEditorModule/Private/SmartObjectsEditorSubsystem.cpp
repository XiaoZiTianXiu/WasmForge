// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SmartObjectsEditorSubsystem.h"
#include "Editor.h"
#include "EditorBuildUtils.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "PropertyBindingBindableStructDescriptor.h"
#include "PropertyBindingBindingCollection.h"
#include "PropertyBindingBindingCollectionOwner.h"
#include "PropertyBindingDataView.h"
#include "PropertyBindingExtension.h"
#include "PropertyBindingTypes.h"
#include "PropertyEditorModule.h"
#include "SmartObjectDefinition.h"
#include "SmartObjectDefinitionPropertyBinding.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/SharedStruct.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "WorldConditionQuery.h"
#include "WorldPartitionSmartObjectCollectionBuilder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SmartObjectsEditorSubsystem)

namespace UE::SmartObject::Editor::Private
{

enum class EBindingOwner : uint8
{
	None,
	Parameters,
	Definition,
	Slot,
	SlotData,
};

bool RaiseIfNoDefinition(const USmartObjectDefinition* Definition)
{
	if (Definition == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Pass the Smart Object definition; got None."));
		return true;
	}
	return false;
}

FGuid GetParametersID(const IPropertyBindingBindingCollectionOwner& Owner)
{
	// The definition offers its parameters as the only source, to every target.
	TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Sources;
	Owner.GetBindableStructs(FGuid(), Sources);
	return Sources.IsEmpty() ? FGuid() : Sources[0].Get().ID;
}

EBindingOwner GetBindingOwner(const USmartObjectDefinition& Definition, const FGuid ID)
{
	const IPropertyBindingBindingCollectionOwner& Owner = Definition;
	if (!ID.IsValid())
	{
		return EBindingOwner::None;
	}
	if (ID == GetParametersID(Owner))
	{
		return EBindingOwner::Parameters;
	}
	if (ID == Owner.GetFallbackStructID())
	{
		return EBindingOwner::Definition;
	}
	for (const FSmartObjectSlotDefinition& Slot : Definition.GetSlots())
	{
		if (ID == Slot.ID)
		{
			return EBindingOwner::Slot;
		}
		for (const FSmartObjectDefinitionDataProxy& DataProxy : Slot.DefinitionData)
		{
			if (ID == DataProxy.ID)
			{
				return EBindingOwner::SlotData;
			}
		}
	}
	return EBindingOwner::None;
}

/** Properties the details panel shows under a slot or data entry carry that owner's ID, so they are not addressed from their container. */
bool IsAddressedByAnotherOwner(const EBindingOwner Owner, const FName FirstPropertyName)
{
	static const FName SlotsName(TEXT("Slots"));
	static const FName DefinitionDataName(TEXT("DefinitionData"));
	return (Owner == EBindingOwner::Definition && (FirstPropertyName == SlotsName || FirstPropertyName == DefinitionDataName))
		|| (Owner == EBindingOwner::Slot && FirstPropertyName == DefinitionDataName);
}

bool HasNoBindingMetaData(const FProperty& Property)
{
	if (Property.HasMetaData(UE::PropertyBinding::MetaDataNoBindingName))
	{
		return true;
	}
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
	{
		return StructProperty->Struct != nullptr && StructProperty->Struct->HasMetaData(UE::PropertyBinding::MetaDataNoBindingName);
	}
	if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&Property))
	{
		return ObjectProperty->PropertyClass != nullptr && ObjectProperty->PropertyClass->HasMetaData(UE::PropertyBinding::MetaDataNoBindingName);
	}
	return false;
}

/** An array's element property carries no flags or metadata of its own; the array property declared in the struct does. */
const FProperty& GetDeclaredProperty(const FProperty& Property)
{
	if (const FArrayProperty* ArrayProperty = Property.GetOwner<FArrayProperty>())
	{
		return *ArrayProperty;
	}
	return Property;
}

/** A row the details panel shows, under which binding is not switched off. */
bool CanContainBindingTarget(const FProperty& Property)
{
	static const FName HiddenName(TEXT("Hidden"));
	const FProperty& Declared = GetDeclaredProperty(Property);
	// Editor-only properties are stripped from cooked data, where a path through them cannot resolve and stops every binding of the definition.
	return Declared.HasAnyPropertyFlags(CPF_Edit) && !Declared.HasAnyPropertyFlags(CPF_EditorOnly) && !Declared.HasMetaData(HiddenName)
		&& !HasNoBindingMetaData(Declared) && !HasNoBindingMetaData(Property);
}

/** A row the binding extension puts a binding button on. Read-only rows and instanced objects are left out. */
bool IsBindingTarget(const FProperty& Property)
{
	constexpr EPropertyFlags RefusedFlags = CPF_EditConst | CPF_PersistentInstance | CPF_EditorOnly | CPF_Config | CPF_Deprecated;
	const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property);
	return CanContainBindingTarget(Property)
		&& !GetDeclaredProperty(Property).HasAnyPropertyFlags(RefusedFlags) && !Property.HasAnyPropertyFlags(CPF_PersistentInstance)
		&& (ArrayProperty == nullptr || !ArrayProperty->Inner->HasAnyPropertyFlags(CPF_PersistentInstance));
}

/**
 * Whether the details panel shows the struct's members as rows. A struct with a custom widget (a tag query, a GUID) is shown as one
 * value, except number structs such as vectors, rotators and colors, whose members stay editable rows.
 */
bool ShowsMembers(const UScriptStruct& Struct)
{
	// The World Condition customizations lay out the editable conditions, and each condition's properties, as rows.
	if (&Struct == FWorldConditionQueryDefinition::StaticStruct() || &Struct == FWorldConditionEditable::StaticStruct())
	{
		return true;
	}
	const FPropertyEditorModule& PropertyEditor = FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	if (!PropertyEditor.IsCustomizedStruct(&Struct, FCustomPropertyTypeLayoutMap()))
	{
		return true;
	}
	for (TFieldIterator<FProperty> PropertyIt(&Struct); PropertyIt; ++PropertyIt)
	{
		if (!PropertyIt->IsA<FNumericProperty>())
		{
			return false;
		}
	}
	return true;
}

FString PathToScriptString(const FPropertyBindingPath& Path)
{
	TStringBuilder<256> Builder;
	for (const FPropertyBindingPathSegment& Segment : Path.GetSegments())
	{
		if (Builder.Len() > 0)
		{
			Builder << TEXT('.');
		}
		Builder << Segment.GetName();
		if (Segment.GetArrayIndex() != INDEX_NONE)
		{
			Builder << TEXT('[') << Segment.GetArrayIndex() << TEXT(']');
		}
	}
	return FString(Builder);
}

/**
 * Walks Path over the live data before the engine's resolver does, since the resolver asserts on an index past the end of an instanced
 * struct container. Refuses paths that go through an object or through data held in a shared struct or struct container (a query's
 * compiled conditions), and array indices out of range. A segment that names no property is left to the resolver, which handles renames.
 */
bool CheckPathAgainstValue(const FPropertyBindingDataView& DataView, const FPropertyBindingPath& Path, FString& OutError)
{
	static const FName SharedStructName(TEXT("SharedStruct"));
	static const FName ConstSharedStructName(TEXT("ConstSharedStruct"));
	static const FName InstancedStructContainerName(TEXT("InstancedStructContainer"));

	const UStruct* Struct = DataView.GetStruct();
	const uint8* Memory = static_cast<const uint8*>(DataView.GetMemory());
	const TConstArrayView<FPropertyBindingPathSegment> Segments = Path.GetSegments();
	for (int32 Index = 0; Index < Segments.Num() && Struct != nullptr && Memory != nullptr; Index++)
	{
		const FPropertyBindingPathSegment& Segment = Segments[Index];
		const FProperty* Property = Struct->FindPropertyByName(Segment.GetName());
		if (Property == nullptr)
		{
			return true;
		}

		const uint8* Value = Property->ContainerPtrToValuePtr<uint8>(Memory);
		const FProperty* ValueProperty = Property;
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property); ArrayProperty != nullptr && Segment.GetArrayIndex() != INDEX_NONE)
		{
			FScriptArrayHelper Helper(ArrayProperty, Value);
			if (!Helper.IsValidIndex(Segment.GetArrayIndex()))
			{
				OutError = FString::Printf(TEXT("'%s[%d]' is out of range; the array has %d elements."), *Property->GetName(), Segment.GetArrayIndex(), Helper.Num());
				return false;
			}
			Value = Helper.GetRawPtr(Segment.GetArrayIndex());
			ValueProperty = ArrayProperty->Inner;
		}
		if (Index + 1 == Segments.Num())
		{
			return true;
		}

		if (ValueProperty->IsA<FObjectPropertyBase>())
		{
			OutError = FString::Printf(TEXT("'%s' references an object; properties inside objects cannot be bound from a definition."), *Property->GetName());
			return false;
		}
		const FStructProperty* StructProperty = CastField<FStructProperty>(ValueProperty);
		if (StructProperty == nullptr || StructProperty->Struct == nullptr)
		{
			return true;
		}
		const FName StructName = StructProperty->Struct->GetFName();
		if (StructName == SharedStructName || StructName == ConstSharedStructName || StructName == InstancedStructContainerName)
		{
			OutError = FString::Printf(TEXT("'%s' holds internal compiled data; address a condition through SelectionPreconditions.EditableConditions[i].Condition."), *Property->GetName());
			return false;
		}
		if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
		{
			const FInstancedStruct& Instanced = *reinterpret_cast<const FInstancedStruct*>(Value);
			Struct = Instanced.GetScriptStruct();
			Memory = Instanced.GetMemory();
		}
		else
		{
			Struct = StructProperty->Struct;
			Memory = Value;
		}
	}
	return true;
}

bool ResolvePath(const USmartObjectDefinition& Definition, const FPropertyBindingPath& Path, TArray<FPropertyBindingPathIndirection>& OutIndirections, FString& OutError)
{
	const IPropertyBindingBindingCollectionOwner& Owner = Definition;
	FPropertyBindingDataView DataView;
	if (!Owner.GetBindingDataViewByID(Path.GetStructID(), DataView))
	{
		OutError = FString::Printf(TEXT("The owner %s is not in this definition."), *Path.GetStructID().ToString());
		return false;
	}
	return CheckPathAgainstValue(DataView, Path, OutError) && Path.ResolveIndirectionsWithValue(DataView, OutIndirections, &OutError);
}

FSmartObjectBindingEndpoint MakeEndpoint(const USmartObjectDefinition& Definition, const FPropertyBindingPath& Path)
{
	const IPropertyBindingBindingCollectionOwner& Owner = Definition;
	FSmartObjectBindingEndpoint Endpoint;
	Endpoint.OwnerID = Path.GetStructID();
	Endpoint.Path = PathToScriptString(Path);
	Endpoint.BindingPath = Path;

	TInstancedStruct<FPropertyBindingBindableStructDescriptor> Descriptor;
	if (Owner.GetBindableStructByID(Path.GetStructID(), Descriptor))
	{
		// An unnamed slot's descriptor has no name; fall back to its type so the owner stays recognizable.
		Endpoint.OwnerName = !Descriptor.Get().Name.IsNone() || Descriptor.Get().Struct == nullptr ? Descriptor.Get().Name : Descriptor.Get().Struct->GetFName();
		if (Path.GetSegments().IsEmpty() && Descriptor.Get().Struct != nullptr)
		{
			Endpoint.Type = Descriptor.Get().Struct->GetName();
		}
	}

	TArray<FPropertyBindingPathIndirection> Indirections;
	if (FString Error; !Path.GetSegments().IsEmpty() && ResolvePath(Definition, Path, Indirections, Error) && !Indirections.IsEmpty())
	{
		Endpoint.Type = Indirections.Last().GetProperty()->GetCPPType();
	}
	return Endpoint;
}

void GatherTargets(const UStruct& Struct, const void* Value, const FGuid OwnerID, const EBindingOwner OwnerKind,
	TArray<FPropertyBindingPathSegment>& InOutSegments, TArray<FPropertyBindingPath>& OutPaths);

/**
 * In a World Condition query the panel shows only the conditions: the query's editable condition list and each row's condition struct
 * are containers without a binding button of their own, and the row's operator and invert widgets are not property rows.
 * @return whether Member of Struct is shown, and set bOutContainerOnly when it is shown only to hold bindable rows.
 */
bool IsShownMember(const UStruct& Struct, const FProperty& Member, bool& bOutContainerOnly)
{
	static const FName EditableConditionsName(TEXT("EditableConditions"));
	static const FName ConditionName(TEXT("Condition"));
	bOutContainerOnly = false;
	if (&Struct == FWorldConditionQueryDefinition::StaticStruct())
	{
		bOutContainerOnly = true;
		return Member.GetFName() == EditableConditionsName;
	}
	if (&Struct == FWorldConditionEditable::StaticStruct())
	{
		bOutContainerOnly = true;
		return Member.GetFName() == ConditionName;
	}
	return true;
}

const FArrayProperty* GetConditionRowsProperty()
{
	return CastField<FArrayProperty>(FWorldConditionQueryDefinition::StaticStruct()->FindPropertyByName(TEXT("EditableConditions")));
}

/** Whether condition rows 0 to RowIndex all compile: compiling drops empty rows and rows the schema does not allow. */
bool AreConditionRowsCompilable(const void* QueryMemory, const int32 RowIndex)
{
	const FWorldConditionQueryDefinition& Query = *static_cast<const FWorldConditionQueryDefinition*>(QueryMemory);
	const UWorldConditionSchema* Schema = Query.GetSchemaClass().Get() != nullptr ? Query.GetSchemaClass().GetDefaultObject() : nullptr;
	const FArrayProperty* RowsProperty = GetConditionRowsProperty();
	if (Schema == nullptr || RowsProperty == nullptr)
	{
		return false;
	}
	FScriptArrayHelper Rows(RowsProperty, RowsProperty->ContainerPtrToValuePtr<void>(QueryMemory));
	if (!Rows.IsValidIndex(RowIndex))
	{
		return false;
	}
	for (int32 Index = 0; Index <= RowIndex; Index++)
	{
		const UScriptStruct* ConditionType = reinterpret_cast<const FWorldConditionEditable*>(Rows.GetRawPtr(Index))->Condition.GetScriptStruct();
		if (ConditionType == nullptr || !Schema->IsStructAllowed(ConditionType))
		{
			return false;
		}
	}
	return true;
}

/** Whether the compiled conditions hold row RowIndex; a query edited without being recompiled can lack it. */
bool IsConditionRowInCompiledQuery(const void* QueryMemory, const int32 RowIndex)
{
	const FWorldConditionQuerySharedDefinition* Compiled = static_cast<const FWorldConditionQueryDefinition*>(QueryMemory)->GetSharedDefinition();
	return Compiled != nullptr && Compiled->GetConditions().Num() > RowIndex;
}

/**
 * The definition retargets a binding on condition row RowIndex to compiled condition RowIndex. A row can be bound only when it and every
 * earlier row compile and the compiled query holds it, or the binding lands on another condition or past the end of the compiled ones.
 */
bool IsConditionRowCompiledInPlace(const void* QueryMemory, const int32 RowIndex)
{
	return AreConditionRowsCompilable(QueryMemory, RowIndex) && IsConditionRowInCompiledQuery(QueryMemory, RowIndex);
}

/** Adds the value of the property at the last segment, then what it contains: struct members, instanced struct members and array elements. */
void GatherValueTargets(const FProperty& Property, const void* ContainerMemory, const void* Value, const FGuid OwnerID, const EBindingOwner OwnerKind,
	const bool bContainerOnly, TArray<FPropertyBindingPathSegment>& InOutSegments, TArray<FPropertyBindingPath>& OutPaths)
{
	if (!bContainerOnly && IsBindingTarget(Property))
	{
		OutPaths.Emplace(OwnerID, InOutSegments);
	}

	if (const FStructProperty* StructProperty = CastField<FStructProperty>(&Property))
	{
		if (StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get())
		{
			// As the details panel does, an instanced struct's members are offered only when it holds a value.
			const FInstancedStruct* Instanced = static_cast<const FInstancedStruct*>(Value);
			if (const UScriptStruct* InstancedType = Instanced != nullptr ? Instanced->GetScriptStruct() : nullptr)
			{
				InOutSegments.Last().SetInstanceStruct(InstancedType, EPropertyBindingPropertyAccessType::StructInstance);
				GatherTargets(*InstancedType, Instanced->GetMemory(), OwnerID, OwnerKind, InOutSegments, OutPaths);
				InOutSegments.Last().SetInstanceStruct(nullptr, EPropertyBindingPropertyAccessType::Offset);
			}
		}
		else if (StructProperty->Struct != nullptr && StructProperty->Struct != TBaseStructure<FSharedStruct>::Get() && ShowsMembers(*StructProperty->Struct))
		{
			GatherTargets(*StructProperty->Struct, Value, OwnerID, OwnerKind, InOutSegments, OutPaths);
		}
	}
	else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
	{
		if (Value == nullptr)
		{
			return;
		}
		const bool bConditionRows = ArrayProperty == GetConditionRowsProperty();
		FScriptArrayHelper Helper(ArrayProperty, Value);
		for (int32 Index = 0; Index < Helper.Num(); Index++)
		{
			if (bConditionRows && (ContainerMemory == nullptr || !IsConditionRowCompiledInPlace(ContainerMemory, Index)))
			{
				continue;
			}
			InOutSegments.Last().SetArrayIndex(Index);
			GatherValueTargets(*ArrayProperty->Inner, Value, Helper.GetRawPtr(Index), OwnerID, OwnerKind, bContainerOnly, InOutSegments, OutPaths);
		}
		InOutSegments.Last().SetArrayIndex(INDEX_NONE);
	}
}

void GatherTargets(const UStruct& Struct, const void* Value, const FGuid OwnerID, const EBindingOwner OwnerKind,
	TArray<FPropertyBindingPathSegment>& InOutSegments, TArray<FPropertyBindingPath>& OutPaths)
{
	for (TFieldIterator<FProperty> PropertyIt(&Struct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		bool bContainerOnly = false;
		if (!CanContainBindingTarget(*Property) || Property->ArrayDim != 1 || !IsShownMember(Struct, *Property, bContainerOnly)
			|| (InOutSegments.IsEmpty() && IsAddressedByAnotherOwner(OwnerKind, Property->GetFName())))
		{
			continue;
		}
		InOutSegments.Emplace(Property->GetFName());
		GatherValueTargets(*Property, Value, Value != nullptr ? Property->ContainerPtrToValuePtr<void>(Value) : nullptr, OwnerID, OwnerKind, bContainerOnly, InOutSegments, OutPaths);
		InOutSegments.Pop();
	}
}

/** Parameters and their struct members, as the binding menu lists them; it offers no array elements. */
void GatherSources(const UStruct& Struct, const FGuid OwnerID, TArray<FPropertyBindingPathSegment>& InOutSegments, TArray<FPropertyBindingPath>& OutPaths)
{
	for (TFieldIterator<FProperty> PropertyIt(&Struct); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		if (!UE::PropertyBinding::IsPropertyBindable(*Property) || Property->ArrayDim != 1)
		{
			continue;
		}
		InOutSegments.Emplace(Property->GetFName());
		OutPaths.Emplace(OwnerID, InOutSegments);
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (StructProperty != nullptr && StructProperty->Struct != nullptr && StructProperty->Struct != TBaseStructure<FInstancedStruct>::Get()
			&& StructProperty->Struct != TBaseStructure<FSharedStruct>::Get())
		{
			GatherSources(*StructProperty->Struct, OwnerID, InOutSegments, OutPaths);
		}
		InOutSegments.Pop();
	}
}

/** @return the target's leaf property, or null with the reason in OutError. */
const FProperty* ValidateTarget(const USmartObjectDefinition& Definition, const FPropertyBindingPath& Target, FString& OutError)
{
	const EBindingOwner OwnerKind = GetBindingOwner(Definition, Target.GetStructID());
	if (OwnerKind == EBindingOwner::None)
	{
		OutError = FString::Printf(TEXT("The target's owner %s is not in this definition; use an address from GetBindableTargets or ResolveBindingPath."), *Target.GetStructID().ToString());
		return nullptr;
	}
	if (OwnerKind == EBindingOwner::Parameters)
	{
		OutError = TEXT("Parameters are binding sources; bind a property of the definition, a slot or slot data to them.");
		return nullptr;
	}
	if (Target.GetSegments().IsEmpty())
	{
		OutError = TEXT("The target addresses a whole owner; address one of its properties.");
		return nullptr;
	}
	if (IsAddressedByAnotherOwner(OwnerKind, Target.GetSegments()[0].GetName()))
	{
		OutError = OwnerKind == EBindingOwner::Definition && Target.GetSegments()[0].GetName() == TEXT("Slots")
			? TEXT("Address a slot's properties from the slot's ID, not from the definition.")
			: TEXT("Address slot data properties from the data entry's ID; definition-level data cannot be bound.");
		return nullptr;
	}

	TArray<FPropertyBindingPathIndirection> Indirections;
	if (!ResolvePath(Definition, Target, Indirections, OutError) || Indirections.IsEmpty())
	{
		OutError = FString::Printf(TEXT("The target does not resolve: %s"), *OutError);
		return nullptr;
	}
	for (int32 Index = 0; Index < Indirections.Num(); Index++)
	{
		const FProperty* Property = Indirections[Index].GetProperty();
		const UStruct* Container = Indirections[Index].GetContainerStruct();
		bool bContainerOnly = false;
		if (Container != nullptr && !IsShownMember(*Container, GetDeclaredProperty(*Property), bContainerOnly))
		{
			OutError = FString::Printf(TEXT("'%s' cannot be bound: the details panel does not show it as a row."), *Property->GetName());
			return nullptr;
		}
		if (bContainerOnly && Index + 1 == Indirections.Num())
		{
			OutError = FString::Printf(TEXT("'%s' cannot be bound itself; bind a property of the condition."), *Property->GetName());
			return nullptr;
		}
		if (!CanContainBindingTarget(*Property))
		{
			OutError = FString::Printf(TEXT("'%s' cannot be bound: it is not editable or does not allow bindings."), *Property->GetName());
			return nullptr;
		}
		if (Indirections[Index].GetArrayIndex() != INDEX_NONE && Indirections[Index].GetAccessType() != EPropertyBindingPropertyAccessType::IndexArray)
		{
			OutError = FString::Printf(TEXT("'%s' is not an array; address it without an index."), *Property->GetName());
			return nullptr;
		}
		if (Index + 1 < Indirections.Num() && Property->IsA<FObjectPropertyBase>())
		{
			OutError = FString::Printf(TEXT("'%s' references an object; properties inside objects cannot be bound from a definition."), *Property->GetName());
			return nullptr;
		}
		const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
		if (Index + 1 < Indirections.Num() && StructProperty != nullptr && StructProperty->Struct != nullptr
			&& StructProperty->Struct != TBaseStructure<FInstancedStruct>::Get() && !ShowsMembers(*StructProperty->Struct))
		{
			OutError = FString::Printf(TEXT("The details panel shows '%s' (%s) as one value; bind the whole property."), *Property->GetName(), *StructProperty->Struct->GetName());
			return nullptr;
		}
	}
	// The definition retargets a binding on a condition row by row index, so the row must compile to the same index.
	for (int32 SegmentIndex = 1; SegmentIndex < Target.GetSegments().Num(); SegmentIndex++)
	{
		const FPropertyBindingPathSegment& Segment = Target.GetSegments()[SegmentIndex];
		if (Segment.GetName() != TEXT("EditableConditions") || Segment.GetArrayIndex() == INDEX_NONE)
		{
			continue;
		}
		const FPropertyBindingPath QueryPath(Target.GetStructID(), Target.GetSegments().Left(SegmentIndex));
		TArray<FPropertyBindingPathIndirection> QueryIndirections;
		FString QueryError;
		const FStructProperty* QueryProperty = ResolvePath(Definition, QueryPath, QueryIndirections, QueryError) && !QueryIndirections.IsEmpty()
			? CastField<FStructProperty>(QueryIndirections.Last().GetProperty()) : nullptr;
		if (QueryProperty != nullptr && QueryProperty->Struct == FWorldConditionQueryDefinition::StaticStruct()
			&& !IsConditionRowCompiledInPlace(QueryIndirections.Last().GetPropertyAddress(), Segment.GetArrayIndex()))
		{
			OutError = FString::Printf(TEXT("Condition %d cannot be bound: it or an earlier condition is empty or not allowed by the schema, so it is not compiled at that index."),
				Segment.GetArrayIndex());
			if (AreConditionRowsCompilable(QueryIndirections.Last().GetPropertyAddress(), Segment.GetArrayIndex()))
			{
				OutError = FString::Printf(TEXT("Condition %d cannot be bound: the query has not been compiled since it changed; recompile it (WorldConditionsEditorSubsystem.InitializeQueries)."),
					Segment.GetArrayIndex());
			}
			return nullptr;
		}
	}

	const FProperty* Leaf = Indirections.Last().GetProperty();
	if (!IsBindingTarget(*Leaf))
	{
		OutError = FString::Printf(TEXT("'%s' cannot be bound: the details panel offers no binding for it."), *Leaf->GetName());
		return nullptr;
	}
	return Leaf;
}

bool ValidateSource(const USmartObjectDefinition& Definition, const FPropertyBindingPath& Source, const FGuid TargetOwnerID, const FProperty& TargetProperty,
	EPropertyCompatibility& OutCompatibility, FString& OutError)
{
	const IPropertyBindingBindingCollectionOwner& Owner = Definition;
	TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Sources;
	Owner.GetBindableStructs(TargetOwnerID, Sources);
	const FPropertyBindingBindableStructDescriptor* SourceDescriptor = nullptr;
	for (const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Candidate : Sources)
	{
		if (Candidate.Get().ID == Source.GetStructID())
		{
			SourceDescriptor = &Candidate.Get();
		}
	}
	if (SourceDescriptor == nullptr)
	{
		OutError = TEXT("A Smart Object binding reads from the definition's parameters; the source is not one of them.");
		return false;
	}

	if (Source.GetSegments().IsEmpty())
	{
		OutCompatibility = UE::PropertyBinding::IsStructCompatibleWithProperty(SourceDescriptor->Struct, &TargetProperty)
			? EPropertyCompatibility::Compatible : EPropertyCompatibility::Incompatible;
	}
	else
	{
		if (Source.GetSegments().ContainsByPredicate([](const FPropertyBindingPathSegment& Segment) { return Segment.GetArrayIndex() != INDEX_NONE; }))
		{
			OutError = TEXT("The binding menu offers no array elements as sources; bind to the whole array parameter.");
			return false;
		}
		TArray<FPropertyBindingPathIndirection> Indirections;
		if (!ResolvePath(Definition, Source, Indirections, OutError) || Indirections.IsEmpty())
		{
			OutError = FString::Printf(TEXT("The source does not resolve: %s"), *OutError);
			return false;
		}
		for (const FPropertyBindingPathIndirection& Indirection : Indirections)
		{
			if (!UE::PropertyBinding::IsPropertyBindable(*Indirection.GetProperty()))
			{
				OutError = FString::Printf(TEXT("'%s' cannot be a binding source."), *Indirection.GetProperty()->GetName());
				return false;
			}
		}
		OutCompatibility = UE::PropertyBinding::GetPropertyCompatibility(Indirections.Last().GetProperty(), &TargetProperty);
	}

	if (OutCompatibility == EPropertyCompatibility::Incompatible)
	{
		OutError = FString::Printf(TEXT("'%s' cannot be copied into '%s' (%s)."),
			*PathToScriptString(Source), *TargetProperty.GetName(), *TargetProperty.GetCPPType());
		return false;
	}
	return true;
}

/**
 * Compiles the World Condition queries the target path goes through, as the details panel does after every edit. The definition retargets
 * a binding on condition row i to compiled condition i, so rows changed without a change notification would otherwise bind another condition.
 */
void CompileTargetQueries(USmartObjectDefinition& Definition, const FPropertyBindingPath& Target)
{
	static const FName EditableConditionsName(TEXT("EditableConditions"));
	for (int32 SegmentIndex = 1; SegmentIndex < Target.GetSegments().Num(); SegmentIndex++)
	{
		if (Target.GetSegments()[SegmentIndex].GetName() != EditableConditionsName)
		{
			continue;
		}
		const FPropertyBindingPath QueryPath(Target.GetStructID(), Target.GetSegments().Left(SegmentIndex));
		TArray<FPropertyBindingPathIndirection> Indirections;
		FString Error;
		if (!ResolvePath(Definition, QueryPath, Indirections, Error) || Indirections.IsEmpty())
		{
			continue;
		}
		const FStructProperty* QueryProperty = CastField<FStructProperty>(Indirections.Last().GetProperty());
		if (QueryProperty != nullptr && QueryProperty->Struct == FWorldConditionQueryDefinition::StaticStruct())
		{
			const_cast<FWorldConditionQueryDefinition*>(static_cast<const FWorldConditionQueryDefinition*>(Indirections.Last().GetPropertyAddress()))->Initialize(&Definition);
		}
	}
}

/** Validates, then adds the binding and lets the definition update its bindings and apply the parameter value. */
bool ApplyBinding(USmartObjectDefinition& Definition, const FPropertyBindingPath& Target, const FPropertyBindingPath& Source)
{
	CompileTargetQueries(Definition, Target);
	FString Error;
	const FProperty* TargetProperty = ValidateTarget(Definition, Target, Error);
	EPropertyCompatibility Compatibility = EPropertyCompatibility::Incompatible;
	if (TargetProperty == nullptr || !ValidateSource(Definition, Source, Target.GetStructID(), *TargetProperty, Compatibility, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return false;
	}

	IPropertyBindingBindingCollectionOwner& Owner = Definition;
	FPropertyBindingBindingCollection* Bindings = Owner.GetEditorPropertyBindings();
	check(Bindings);
	Definition.Modify();
	Bindings->AddBinding(Source, Target);
	Owner.OnPropertyBindingChanged(Source, Target);

	// Updating the bindings drops one whose copy cannot be set up, which the type check does not always foresee.
	if (!Bindings->HasBinding(Target))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The definition could not set up the copy for this binding and removed it; see the Output Log."));
		return false;
	}
	return true;
}

} // namespace UE::SmartObject::Editor::Private

void USmartObjectsEditorSubsystem::BuildWorldPartitionCollections(UWorld* World) const
{
	if (World == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Pass the World Partition world to build; got None."));
		return;
	}

	if (World->IsGameWorld())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Smart Object collections are built for the editor world, not for a play session."));
		return;
	}

	// Opening the blank map the build starts from would end the play session.
	if (GEditor->PlayWorld != nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Stop the play session first; the Smart Object collection build reloads the map."));
		return;
	}

	if (!UWorldPartitionSmartObjectCollectionBuilder::CanBuildCollections(World, NAME_None))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("World '%s' is not a World Partition world; rebuild its collection with ASmartObjectPersistentCollection.RebuildCollection."),
			*World->GetName()));
		return;
	}

	// The Build menu builds the open map; building another world would unload the open map and load that one.
	const UWorld* OpenWorld = GEditor->GetEditorWorldContext().World();
	if (World != OpenWorld)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Pass the world open in the editor ('%s'); got '%s'."),
			*GetNameSafe(OpenWorld), *World->GetName()));
		return;
	}

	// The build loads the map from disk in a separate process.
	if (!FPackageName::DoesPackageExist(World->GetPackage()->GetName()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Save map '%s' first; the build loads it from disk."), *World->GetName()));
		return;
	}

	// The build reloads the map, and with unsaved map changes the editor would first ask, in a modal dialog, whether to save them.
	TArray<UPackage*> DirtyWorldPackages;
	FEditorFileUtils::GetDirtyWorldPackages(DirtyWorldPackages);
	if (!DirtyWorldPackages.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Save or discard the changes to %d map package(s) first; the build reloads the map."), DirtyWorldPackages.Num()));
		return;
	}

	if (UWorldPartitionSmartObjectCollectionBuilder::BuildCollections(World, NAME_None) != EEditorBuildResult::Success)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The Smart Object collection build failed or was cancelled; see WPSmartObjectCollectionBuilderLog.txt."));
	}
}

TArray<FSmartObjectBindingEndpoint> USmartObjectsEditorSubsystem::GetBindableTargets(USmartObjectDefinition* Definition) const
{
	using namespace UE::SmartObject::Editor::Private;
	TArray<FSmartObjectBindingEndpoint> Endpoints;
	if (RaiseIfNoDefinition(Definition))
	{
		return Endpoints;
	}

	const IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	TArray<FGuid> OwnerIDs = { Owner.GetFallbackStructID() };
	for (const FSmartObjectSlotDefinition& Slot : Definition->GetSlots())
	{
		OwnerIDs.Add(Slot.ID);
		for (const FSmartObjectDefinitionDataProxy& DataProxy : Slot.DefinitionData)
		{
			OwnerIDs.Add(DataProxy.ID);
		}
	}

	TArray<FPropertyBindingPath> Paths;
	for (const FGuid& OwnerID : OwnerIDs)
	{
		FPropertyBindingDataView DataView;
		if (Owner.GetBindingDataViewByID(OwnerID, DataView) && DataView.GetStruct() != nullptr)
		{
			TArray<FPropertyBindingPathSegment> Segments;
			GatherTargets(*DataView.GetStruct(), DataView.GetMemory(), OwnerID, GetBindingOwner(*Definition, OwnerID), Segments, Paths);
		}
	}
	for (const FPropertyBindingPath& Path : Paths)
	{
		Endpoints.Add(MakeEndpoint(*Definition, Path));
	}
	return Endpoints;
}

TArray<FSmartObjectBindingEndpoint> USmartObjectsEditorSubsystem::GetBindingSources(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target) const
{
	using namespace UE::SmartObject::Editor::Private;
	TArray<FSmartObjectBindingEndpoint> Endpoints;
	if (RaiseIfNoDefinition(Definition))
	{
		return Endpoints;
	}
	FString Error;
	const FProperty* TargetProperty = ValidateTarget(*Definition, Target, Error);
	if (TargetProperty == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return Endpoints;
	}

	const IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Sources;
	Owner.GetBindableStructs(Target.GetStructID(), Sources);
	TArray<FPropertyBindingPath> Promotable;
	for (const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Source : Sources)
	{
		if (Source.Get().Struct == nullptr)
		{
			continue;
		}
		TArray<FPropertyBindingPath> Paths = { FPropertyBindingPath(Source.Get().ID) };
		TArray<FPropertyBindingPathSegment> Segments;
		GatherSources(*Source.Get().Struct, Source.Get().ID, Segments, Paths);
		for (const FPropertyBindingPath& Path : Paths)
		{
			EPropertyCompatibility Compatibility = EPropertyCompatibility::Incompatible;
			if (ValidateSource(*Definition, Path, Target.GetStructID(), *TargetProperty, Compatibility, Error))
			{
				if (Compatibility == EPropertyCompatibility::Compatible)
				{
					Endpoints.Add(MakeEndpoint(*Definition, Path));
				}
				else
				{
					Promotable.Add(Path);
				}
			}
		}
	}
	for (const FPropertyBindingPath& Path : Promotable)
	{
		Endpoints.Add(MakeEndpoint(*Definition, Path));
	}
	return Endpoints;
}

FGuid USmartObjectsEditorSubsystem::GetParametersBindingID(USmartObjectDefinition* Definition) const
{
	using namespace UE::SmartObject::Editor::Private;
	return RaiseIfNoDefinition(Definition) ? FGuid() : GetParametersID(*Definition);
}

FPropertyBindingPath USmartObjectsEditorSubsystem::ResolveBindingPath(USmartObjectDefinition* Definition, const FGuid OwnerID, const FString& Path) const
{
	using namespace UE::SmartObject::Editor::Private;
	if (RaiseIfNoDefinition(Definition))
	{
		return FPropertyBindingPath();
	}

	FPropertyBindingPath Result(OwnerID);
	if (!Result.FromString(Path))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a property path; write internal property names as Foo.Bar[1].Baz."), *Path));
		return FPropertyBindingPath();
	}

	const IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	FPropertyBindingDataView DataView;
	if (!Owner.GetBindingDataViewByID(OwnerID, DataView))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("The owner %s is not in this definition; use the parameters ID, a slot or slot data entry ID, or an endpoint's OwnerID."), *OwnerID.ToString()));
		return FPropertyBindingPath();
	}

	// Fills in instanced struct types, as the binding menu's paths carry them.
	if (FString CheckError; !CheckPathAgainstValue(DataView, Result, CheckError))
	{
		UKismetSystemLibrary::RaiseScriptError(CheckError);
		return FPropertyBindingPath();
	}
	if (FString Error; !Result.UpdateSegmentsFromValue(DataView, &Error))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' does not resolve: %s"), *Path, *Error));
		return FPropertyBindingPath();
	}
	return Result;
}

TArray<FSmartObjectBindingInfo> USmartObjectsEditorSubsystem::GetBindings(USmartObjectDefinition* Definition) const
{
	using namespace UE::SmartObject::Editor::Private;
	TArray<FSmartObjectBindingInfo> Infos;
	if (RaiseIfNoDefinition(Definition))
	{
		return Infos;
	}

	const IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	if (const FPropertyBindingBindingCollection* Bindings = Owner.GetEditorPropertyBindings())
	{
		Bindings->ForEachBinding([Definition, &Infos](const FPropertyBindingBinding& Binding)
			{
				// A binding into a precondition is stored twice; the copy retargeted into the compiled conditions is internal.
				const FSmartObjectDefinitionPropertyBinding& SmartObjectBinding = static_cast<const FSmartObjectDefinitionPropertyBinding&>(Binding);
				if (SmartObjectBinding.TargetPathRetargetingStatus != ESmartObjectPropertyPathRetargetingStatus::RetargetedPath)
				{
					FSmartObjectBindingInfo& Info = Infos.AddDefaulted_GetRef();
					Info.Source = MakeEndpoint(*Definition, Binding.GetSourcePath());
					Info.Target = MakeEndpoint(*Definition, Binding.GetTargetPath());
				}
			});
	}
	return Infos;
}

void USmartObjectsEditorSubsystem::SetBinding(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target, const FPropertyBindingPath& Source) const
{
	using namespace UE::SmartObject::Editor::Private;
	if (!RaiseIfNoDefinition(Definition))
	{
		ApplyBinding(*Definition, Target, Source);
	}
}

void USmartObjectsEditorSubsystem::ClearBinding(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target) const
{
	using namespace UE::SmartObject::Editor::Private;
	if (RaiseIfNoDefinition(Definition))
	{
		return;
	}

	IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	FPropertyBindingBindingCollection* Bindings = Owner.GetEditorPropertyBindings();
	check(Bindings);
	if (!Bindings->HasBinding(Target, FPropertyBindingBindingCollection::ESearchMode::Includes))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The target has no binding to remove."));
		return;
	}
	Definition->Modify();
	Bindings->RemoveBindings(Target, FPropertyBindingBindingCollection::ESearchMode::Includes);
	Owner.OnPropertyBindingChanged(FPropertyBindingPath(), Target);
}

FPropertyBindingPath USmartObjectsEditorSubsystem::PromoteToParameter(USmartObjectDefinition* Definition, const FPropertyBindingPath& Target, const FName ParameterName) const
{
	using namespace UE::SmartObject::Editor::Private;
	if (RaiseIfNoDefinition(Definition))
	{
		return FPropertyBindingPath();
	}

	CompileTargetQueries(*Definition, Target);
	FString Error;
	const FProperty* TargetProperty = ValidateTarget(*Definition, Target, Error);
	if (TargetProperty == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return FPropertyBindingPath();
	}
	if (!UE::PropertyBinding::IsPropertyTypePromotableToParameter(*TargetProperty))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("A parameter cannot hold '%s' (%s), so Promote to Parameter is not offered for it."),
			*TargetProperty->GetName(), *TargetProperty->GetCPPType()));
		return FPropertyBindingPath();
	}
	TArray<FPropertyBindingPathIndirection> Indirections;
	ResolvePath(*Definition, Target, Indirections, Error);
	for (const FPropertyBindingPathIndirection& Indirection : Indirections)
	{
		if (Indirection.GetProperty()->HasMetaData(UE::PropertyBinding::MetaDataNoPromoteToParameter))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' does not allow Promote to Parameter."), *Indirection.GetProperty()->GetName()));
			return FPropertyBindingPath();
		}
	}
	const FName Name = ParameterName.IsNone() ? TargetProperty->GetFName() : ParameterName;
	if (!FInstancedPropertyBag::IsPropertyNameValid(Name))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("'%s' is not a valid parameter name."), *Name.ToString()));
		return FPropertyBindingPath();
	}

	IPropertyBindingBindingCollectionOwner& Owner = *Definition;
	const FGuid ParametersID = GetParametersID(Owner);
	UE::PropertyBinding::FPropertyCreationDescriptor Parameter;
	if (!Owner.CanCreateParameter(ParametersID)
		|| !UE::PropertyBinding::MakePromotedParameter(Owner, Target, *TargetProperty, Name, nullptr, Parameter))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The definition cannot create a parameter for this target."));
		return FPropertyBindingPath();
	}

	Definition->Modify();
	const FPropertyBindingPath ParameterPath = UE::PropertyBinding::AddPromotedParameter(Owner, ParametersID, Parameter);
	return ApplyBinding(*Definition, Target, ParameterPath) ? ParameterPath : FPropertyBindingPath();
}
