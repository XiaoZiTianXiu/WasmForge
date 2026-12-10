// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonSchema/JsonSchemaGeneratorEditor.h"

#include "JsonSchema/JsonSchemaMetadata.h"
#include "JsonSchema/JsonSchemaVisitorStack.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Class.h"
#include "UObject/PropertyOptional.h"
#include "UObject/StrProperty.h"
#include "UObject/UnrealType.h"

using namespace UE::JsonSchema;

class FJsonSchemaMetadataVisitor
{
public:

	explicit FJsonSchemaMetadataVisitor(FJsonSchemaEditorMetadata& InOutputEditorMetadata,
			const FJsonSchemaPropertyFilter& InPropertyFilter = FJsonSchemaPropertyFilter()) :
		OutputEditorMetadata(InOutputEditorMetadata)
	{
	}

	void VisitRoot(const FVisitorTarget& VisitorTarget,
		const FJsonSchemaMemberPath& MemberPath, const FJsonSchemaPropertyFilter& PropertyFilter,
		const void* InstanceMemory)
	{
		const EVisitorStackElementFlags Flags = (VisitorTarget.IsType<FValidConstUStruct>() ?
			EVisitorStackElementFlags::IsRootStruct : EVisitorStackElementFlags::None);

		VisitorStack.Empty(); // Precaution.

		const FVisitorStackElement RootStackElement(VisitorTarget, Flags, MemberPath, PropertyFilter, nullptr, InstanceMemory);
		VisitorStack.Add(RootStackElement);

		while (!VisitorStack.IsEmpty())
		{
			const FVisitorStackElement StackElement = VisitorStack.Pop();
			const int32 FirstChildIndex = VisitorStack.Num();
			bool bChildStructDefaultsOverridden = EnumHasAnyFlags(StackElement.Flags, EVisitorStackElementFlags::EnclosingDefaultOverridesStruct);

			if (StackElement.VisitorTarget.IsType<FValidConstUStruct>())
			{
				VisitUStruct(StackElement.VisitorTarget.Get<FValidConstUStruct>(),
					StackElement.MemberPath, StackElement.PropertyFilter,
					StackElement.Flags, StackElement.InstanceMemory);
			}
			else if (StackElement.VisitorTarget.IsType<FValidConstFProperty>())
			{
				const FValidConstFProperty Property = StackElement.VisitorTarget.Get<FValidConstFProperty>();
				VisitFProperty(Property,
					StackElement.MemberPath, StackElement.PropertyFilter, StackElement.Flags, StackElement.InstanceMemory);
				// A default that differs from its struct's own applies to what is below, not to the member itself.
				bChildStructDefaultsOverridden |= UE::JsonSchema::Metadata::HasOverriddenNestedStructDefaults(Property);
			}

			if (bChildStructDefaultsOverridden)
			{
				for (int32 ChildIndex = FirstChildIndex; ChildIndex < VisitorStack.Num(); ++ChildIndex)
				{
					VisitorStack[ChildIndex].Flags |= EVisitorStackElementFlags::EnclosingDefaultOverridesStruct;
				}
			}
		}
	}

	void VisitFProperty(const FValidConstFProperty Property,
		const FJsonSchemaMemberPath& MemberPath, const FJsonSchemaPropertyFilter& PropertyFilter,
		const EVisitorStackElementFlags Flags, const void* InstanceMemory)
	{
		OutputEditorMetadata.CurrentPropertyMemberPath = MemberPath;

		// Check to see if we should ignore this property.
		if (PropertyFilter.IsPropertyIgnored(Property))
		{
			return;
		}

		const TSharedRef<FJsonObject> PropertyMetadata = UE::JsonSchema::Metadata::GetPropertyMetadata(
			Property, PropertyFilter, EnumHasAnyFlags(Flags, EVisitorStackElementFlags::EnclosingDefaultOverridesStruct));

		if (PropertyMetadata->Values.Num())
		{
			OutputEditorMetadata.SetPropertyMetadataForCurrentPropertyMemberPath(PropertyMetadata);
		}

		// Recurse into inner properties.
		// See all NOTE_JSON_SCHEMA_CHECK_FLAGS_NO_PARMS.
		FJsonSchemaPropertyFilter NewPropertyFilter = PropertyFilter;
		NewPropertyFilter.CheckFlags &= ~CPF_ParmFlags;

		if (const FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			// FInstancedStruct and FInstancedPropertyBag require runtime dispatch: the actual struct
			// type and its memory are resolved from the live instance. Regular structs pass through.
			const UStruct* InnerStruct = nullptr;
			const void* InnerInstanceMemory = nullptr;
			ResolveStructForRecursion(StructProp->Struct, InstanceMemory, InnerStruct, InnerInstanceMemory);
			if (InnerStruct)
			{
				VisitorStack.Emplace(
					FVisitorTarget(TInPlaceType<FValidConstUStruct>(), InnerStruct),
					EVisitorStackElementFlags::None, OutputEditorMetadata.CurrentPropertyMemberPath,
					NewPropertyFilter, nullptr, InnerInstanceMemory);
			}
		}
		else if (const FOptionalProperty* OptProp = CastField<FOptionalProperty>(Property))
		{
			// Unwrap the optional to recurse into its inner struct type, if any.
			if (const FStructProperty* InnerStructProp = CastField<FStructProperty>(OptProp->GetValueProperty()))
			{
				// Get the value pointer only if the optional is set; nullptr otherwise (the
				// downstream ResolveStructForRecursion will safely skip instanced types with no instance).
				const void* OptValueMemory = InstanceMemory
					? OptProp->GetValuePointerForReadIfSet(InstanceMemory)
					: nullptr;
				const UStruct* InnerStruct = nullptr;
				const void* InnerInstanceMemory = nullptr;
				ResolveStructForRecursion(InnerStructProp->Struct, OptValueMemory, InnerStruct, InnerInstanceMemory);
				if (InnerStruct)
				{
					// The generator reads this metadata back, so the defaults collected here must follow the same rule as
					// BuildJsonForOptionalProperty.
					VisitorStack.Emplace(
						FVisitorTarget(TInPlaceType<FValidConstUStruct>(), InnerStruct),
						OptValueMemory ? EVisitorStackElementFlags::None : EVisitorStackElementFlags::EnclosingDefaultOverridesStruct,
						OutputEditorMetadata.CurrentPropertyMemberPath, NewPropertyFilter, nullptr, InnerInstanceMemory);
				}
			}
		}
		else if (FStringView ElementSegment;
			const UStruct* CollectionInnerStruct = GetFPropertyInnerStruct(*Property, ElementSegment))
		{
			// Array/Set/Map inner struct types. No representative instance memory is available
			// (elements may differ at runtime), so metadata is collected statically. Must match the
			// element segment BuildJsonForArrayProperty/Set/Map push in JsonSchemaGenerator.cpp.
			UE_JSON_SCHEMA_SCOPED_MEMBER_PATH_PUSH(OutputEditorMetadata.CurrentPropertyMemberPath, ElementSegment, true);
			VisitorStack.Emplace(
				FVisitorTarget(TInPlaceType<FValidConstUStruct>(), CollectionInnerStruct),
				EVisitorStackElementFlags::None, OutputEditorMetadata.CurrentPropertyMemberPath,
				NewPropertyFilter, nullptr, nullptr);
		}
	}

	void VisitUStruct(const FValidConstUStruct Struct,
		const FJsonSchemaMemberPath& MemberPath, const FJsonSchemaPropertyFilter& PropertyFilter,
		const EVisitorStackElementFlags Flags, const void* InstanceMemory)
	{
		OutputEditorMetadata.CurrentPropertyMemberPath = MemberPath;

		if (EnumHasAnyFlags(Flags, EVisitorStackElementFlags::IsRootStruct))
		{
			OutputEditorMetadata.RootStructMetadata = UE::JsonSchema::Metadata::GetStructMetadata(Struct);
		}

		for (const FProperty* Property : TFieldRange<FProperty>(Struct))
		{
			const FString PropertyName = Property->GetAuthoredName();

			UE_JSON_SCHEMA_SCOPED_MEMBER_PATH_PUSH(OutputEditorMetadata.CurrentPropertyMemberPath, PropertyName,
				!EnumHasAnyFlags(Flags, EVisitorStackElementFlags::IsRootStruct));

			const void* PropertyInstanceMemory = InstanceMemory
				? static_cast<const uint8*>(InstanceMemory) + Property->GetOffset_ForInternal()
				: nullptr;

			VisitorStack.Emplace(
				FVisitorTarget(TInPlaceType<FValidConstFProperty>(), Property),
				EVisitorStackElementFlags::None, OutputEditorMetadata.CurrentPropertyMemberPath, PropertyFilter, nullptr, PropertyInstanceMemory);
		}
	}

private:

	// Resolves the inner struct type and instance memory to use for metadata recursion.
	// For FInstancedStruct and FInstancedPropertyBag, the actual struct type is only known at
	// runtime; OutStruct is set to nullptr (skip recursion) when no valid instance is available.
	// For all other structs, OutStruct is the static struct type and OutInstanceMemory is passed through.
	static void ResolveStructForRecursion(const UScriptStruct* StaticStruct, const void* InstanceMemory,
		const UStruct*& OutStruct, const void*& OutInstanceMemory)
	{
		OutStruct = nullptr;
		OutInstanceMemory = nullptr;

		if (StaticStruct == FInstancedStruct::StaticStruct())
		{
			if (InstanceMemory)
			{
				const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(InstanceMemory);
				if (InstancedStruct->IsValid())
				{
					OutStruct = InstancedStruct->GetScriptStruct();
					OutInstanceMemory = InstancedStruct->GetMemory();
				}
			}
			return;
		}

		if (StaticStruct == FInstancedPropertyBag::StaticStruct())
		{
			if (InstanceMemory)
			{
				const FInstancedPropertyBag* Bag = static_cast<const FInstancedPropertyBag*>(InstanceMemory);
				if (Bag->IsValid())
				{
					if (const UPropertyBag* BagStruct = Bag->GetPropertyBagStruct())
					{
						OutStruct = BagStruct;
						OutInstanceMemory = Bag->GetValue().GetMemory();
					}
				}
			}
			return;
		}

		OutStruct = StaticStruct;
		OutInstanceMemory = InstanceMemory;
	}

	// Returns the inner struct type for collection properties (Array/Set/Map), or nullptr, plus the
	// matching element segment (see JsonSchemaGenerator.cpp's BuildJsonForArrayProperty et al.).
	// FStructProperty and FOptionalProperty are handled directly in VisitFProperty via
	// ResolveStructForRecursion so that instance memory can be propagated correctly.
	const UStruct* GetFPropertyInnerStruct(const FProperty& Property, FStringView& OutElementSegment) const
	{
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&Property))
		{
			if (const FStructProperty* InnerStructProperty = CastField<FStructProperty>(ArrayProperty->Inner))
			{
				OutElementSegment = TEXTVIEW("$element");
				return InnerStructProperty->Struct;
			}
		}
		else if (const FSetProperty* SetProperty = CastField<FSetProperty>(&Property))
		{
			if (const FStructProperty* ElementStructProperty = CastField<FStructProperty>(SetProperty->ElementProp))
			{
				OutElementSegment = TEXTVIEW("$element");
				return ElementStructProperty->Struct;
			}
		}
		else if (const FMapProperty* MapProperty = CastField<FMapProperty>(&Property))
		{
			if (MapProperty->KeyProp->IsA<FStrProperty>())
			{
				if (const FStructProperty* ValueStructProperty = CastField<FStructProperty>(MapProperty->ValueProp))
				{
					OutElementSegment = TEXTVIEW("$value");
					return ValueStructProperty->Struct;
				}
			}
		}
		return nullptr;
	}

	FVisitorStack VisitorStack;
	FJsonSchemaEditorMetadata& OutputEditorMetadata;
};

/*static*/ FJsonSchemaEditorMetadata FJsonSchemaGeneratorEditor::FPropertyToJsonSchemaMetadata(TNotNull<const FProperty*> Property,
	const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory)
{
	FJsonSchemaEditorMetadata EditorMetadata;

	FJsonSchemaMetadataVisitor JsonSchemaMetadataVisitor(EditorMetadata, PropertyFilter);
	JsonSchemaMetadataVisitor.VisitRoot(
		FVisitorTarget(TInPlaceType<FValidConstFProperty>(), Property),
		FJsonSchemaMemberPath(*Property->GetAuthoredName()),
		PropertyFilter,
		InstanceMemory);

	return EditorMetadata;
}

/*static*/ FJsonSchemaEditorMetadata FJsonSchemaGeneratorEditor::UStructToJsonSchemaMetadata(TNotNull<const UStruct*> Struct,
	const FJsonSchemaPropertyFilter& PropertyFilter, const void* InstanceMemory)
{
	FJsonSchemaEditorMetadata EditorMetadata;

	FJsonSchemaMetadataVisitor JsonSchemaMetadataVisitor(EditorMetadata, PropertyFilter);
	JsonSchemaMetadataVisitor.VisitRoot(
		FVisitorTarget(TInPlaceType<FValidConstUStruct>(), Struct),
		FJsonSchemaMemberPath(),
		PropertyFilter,
		InstanceMemory);

	return EditorMetadata;
}
