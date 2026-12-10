// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetErrorReporting.h"

#include "Algo/LevenshteinDistance.h"
#include "Algo/Sort.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Misc/PackageName.h"
#include "UObject/StructOnScope.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/PropertyOptional.h"
#include "UObject/UnrealType.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ToolsetJson.h"
#if WITH_EDITOR
#include "PropertyAccessCheck.h"
#endif

namespace UE::ToolsetRegistry::Internal
{
	void FStringSimilaritySummarizer::SortItems(TArray<FString>& Items) const
	{
		const FString& LocalTarget = Target;
		Algo::SortBy(Items, [&LocalTarget](const FString& Item) { return Algo::LevenshteinDistance(LocalTarget, Item); });
	}

	namespace
	{
		FString ReferencePlaceholderText(const FProperty* Property, FString Title)
		{
			// The schema title of a class property is UClass itself, so the base class comes from the property.
			const bool bClassReference = Title.RemoveFromStart(TEXT("Class@"));
			const UClass* MetaClass = nullptr;
			if (const FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
			{
				MetaClass = ClassProperty->MetaClass;
			}
			else if (const FSoftClassProperty* SoftClassProperty = CastField<FSoftClassProperty>(Property))
			{
				MetaClass = SoftClassProperty->MetaClass;
			}
			if (MetaClass)
			{
				return FString::Printf(TEXT("<class path of %s subclass>"), *MetaClass->GetName());
			}

			const FString ClassName = Title.IsEmpty() ? FString(TEXT("Object")) : FPackageName::ObjectPathToObjectName(Title);
			if (bClassReference)
			{
				return FString::Printf(TEXT("<class path of %s subclass>"), *ClassName);
			}
			if (Property->HasAnyPropertyFlags(CPF_PersistentInstance))
			{
				return FString::Printf(TEXT("<class path of %s subclass, or existing sub-object path>"), *ClassName);
			}
			return FString::Printf(TEXT("<object path of existing %s>"), *ClassName);
		}

		// The refPath placeholder a reference schema describes, naming the class its title carries, or null for any other schema.
		TSharedPtr<FJsonValue> ReferencePlaceholderFromSchema(const TSharedPtr<FJsonObject>& Schema, const FProperty* Property)
		{
			const TSharedPtr<FJsonObject>* Properties = nullptr;
			if (!Schema.IsValid() || !Schema->TryGetObjectField(TEXT("properties"), Properties) || !(*Properties)->HasField(TEXT("refPath")))
			{
				return nullptr;
			}
			FString Title;
			Schema->TryGetStringField(TEXT("title"), Title);
			const TSharedRef<FJsonObject> Placeholder = MakeShared<FJsonObject>();
			Placeholder->SetStringField(TEXT("refPath"), ReferencePlaceholderText(Property, MoveTemp(Title)));
			return MakeShared<FJsonValueObject>(Placeholder);
		}

		// A soft path serializes its empty state as {"refPath": ""}, which says as little as null does.
		bool IsEmptyReference(const FJsonValue& Value)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.TryGetObject(Object) || (*Object)->Values.Num() != 1)
			{
				return false;
			}
			const TSharedPtr<FJsonValue> RefPath = (*Object)->TryGetField(TEXT("refPath"));
			return RefPath.IsValid() && (RefPath->Type == EJson::Null || (RefPath->Type == EJson::String && RefPath->AsString().IsEmpty()));
		}

		TSharedPtr<FJsonValue> FillNullsFromSchema(const TSharedPtr<FJsonValue>& Value, const FProperty* Property);

		void FillStructNullsFromSchema(const TSharedRef<FJsonObject>& Object, const UStruct* Struct)
		{
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				const FString Key = FJsonObjectConverter::StandardizeCase(It->GetAuthoredName());
				if (const TSharedPtr<FJsonValue> Field = Object->TryGetField(Key))
				{
					Object->SetField(Key, FillNullsFromSchema(Field, *It));
				}
			}
		}

		TSharedPtr<FJsonValue> FillNullsFromSchema(const TSharedPtr<FJsonValue>& Value, const FProperty* Property)
		{
			// The built-in converters only recognize the value property of an option, and an unset option serializes as null.
			if (const FOptionalProperty* OptionalProperty = CastField<FOptionalProperty>(Property))
			{
				Property = OptionalProperty->GetValueProperty();
			}

			// An empty converter-owned leaf is the reference case: it becomes its placeholder.
			const bool bConverterOwned = ToolsetJson::HasCustomImporter(Property);
			if (bConverterOwned && (!Value.IsValid() || Value->Type == EJson::Null || IsEmptyReference(*Value)))
			{
				const TSharedPtr<FJsonValue> Placeholder = ReferencePlaceholderFromSchema(ToolsetJson::PropertyToJsonSchema(Property), Property);
				return Placeholder.IsValid() ? Placeholder : Value;
			}
			if (!Value.IsValid())
			{
				return Value;
			}

			// Otherwise descend: a static array's elements share its property, a converter's other shapes are its own and
			// stay as serialized, and a dynamic container recurses into its element type.
			const FProperty* ElementProperty = nullptr;
			if (Property->ArrayDim > 1)
			{
				ElementProperty = Property;
			}
			else if (bConverterOwned)
			{
				return Value;
			}
			else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				ElementProperty = ArrayProperty->Inner;
			}
			else if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
			{
				ElementProperty = SetProperty->ElementProp;
			}

			const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
			if (ElementProperty && Value->TryGetArray(Elements))
			{
				TArray<TSharedPtr<FJsonValue>> Filled;
				Filled.Reserve(Elements->Num());
				for (const TSharedPtr<FJsonValue>& Element : *Elements)
				{
					Filled.Add(FillNullsFromSchema(Element, ElementProperty));
				}
				return MakeShared<FJsonValueArray>(Filled);
			}

			// What is left is an object: a map's values or a struct's fields, filled in place.
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value->TryGetObject(Object))
			{
				return Value;
			}
			if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
			{
				for (TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*Object)->Values)
				{
					Entry.Value = FillNullsFromSchema(Entry.Value, MapProperty->ValueProp);
				}
			}
			else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				FillStructNullsFromSchema(Object->ToSharedRef(), StructProperty->Struct);
			}
			return Value;
		}
	}

	TSharedPtr<FJsonValue> BuildExemplarJson(const FProperty* Property)
	{
		using namespace ToolsetJson;

		// Allocate and default-initialize a temporary value for this property.
		const int32 Size = Property->GetElementSize() * Property->ArrayDim;
		const int32 Alignment = Property->GetMinAlignment();
		void* Temp = FMemory::Malloc(FMath::Max(Size, 1), FMath::Max(Alignment, 1));
		Property->InitializeValue(Temp);

		// For dynamic containers, add one default element so the shape is visible.
		if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProp, Temp);
			Helper.AddValue();
		}
		else if (const FSetProperty* SetProp = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper Helper(SetProp, Temp);
			Helper.AddDefaultValue_Invalid_NeedsRehash();
			Helper.Rehash();
		}
		else if (const FMapProperty* MapProp = CastField<FMapProperty>(Property))
		{
			FScriptMapHelper Helper(MapProp, Temp);
			Helper.AddDefaultValue_Invalid_NeedsRehash();
			Helper.Rehash();
		}

		// PropertyToJsonData takes a non-const FProperty* but only reads the property's type and
		// metadata; it never writes through the pointer, so the const_cast is safe.
		TSharedPtr<FJsonValue> Result = PropertyToJsonData(const_cast<FProperty*>(Property), Temp);

		Property->DestroyValue(Temp);
		FMemory::Free(Temp);
		return FillNullsFromSchema(Result, Property);
	}

	TSharedPtr<FJsonValue> BuildStructExemplarJson(const UStruct* Struct)
	{
		using namespace ToolsetJson;
		if (const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Struct))
		{
			FStructOnScope Scope(ScriptStruct);
			if (TSharedPtr<FJsonObject> Obj = StructToJsonData(ScriptStruct, Scope.GetStructMemory()))
			{
				FillStructNullsFromSchema(Obj.ToSharedRef(), ScriptStruct);
				return MakeShared<FJsonValueObject>(Obj);
			}
		}
		return nullptr;
	}

	FString DescribeUnmatchedKeysOnStruct(const UStruct* Struct, TConstArrayView<FString> Keys)
	{
		TArray<FString> Quoted;

		for (const FString& Key : Keys)
		{
			Quoted.Add(FString::Printf(TEXT("'%s'"), *Key));
		}

		FString Line = FString::Printf(TEXT("no such %s on %s: %s"),
			Quoted.Num() == 1 ? TEXT("field") : TEXT("fields"),
			Struct ? *Struct->GetName() : TEXT("(unknown)"),
			*FString::Join(Quoted, TEXT(", ")));

		// The exemplar enumerates the struct's valid fields as JSON keys, standing in for a separate list.
		if (const TSharedPtr<FJsonValue> Exemplar = BuildStructExemplarJson(Struct))
		{
			Line += FString::Printf(TEXT(". Example: %s"), *JsonToString(Exemplar.ToSharedRef()));
		}

		return Line;
	}

	namespace ToolsetErrorReportingPrivate
	{
		// Shared verb-leading fragments for the property-flags denials (both build configs).
		FString DescribeFlagsDenial(EPropertyAccessResultFlags Access)
		{
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::ReadOnly))
			{
				return TEXT("is read-only");
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditTemplate))
			{
				return TEXT("cannot be edited on templates/CDOs");
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditInstance))
			{
				return TEXT("cannot be edited on instances");
			}
			if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::AccessProtected))
			{
				return TEXT("is not marked for Blueprint or editor access");
			}
			return TEXT("is not editable from script");
		}
	} // namespace ToolsetErrorReportingPrivate

#if WITH_EDITOR
	FString DescribeSetDenial(const UE::PropertyEditor::FPropertyAccessResult& Result)
	{
		using namespace UE::PropertyEditor;
		using namespace ToolsetErrorReportingPrivate;
		switch (Result.Denial)
		{
		case EPropertyAccessDenial::CannotEditChange:
			return TEXT("is not editable in the object's current state (CanEditChange); set the values it depends on in an earlier call");
		case EPropertyAccessDenial::DisabledByEditCondition:
			return FString::Printf(TEXT("is disabled by its EditCondition (%s); set the values it depends on in an earlier call"), *Result.Detail);
		case EPropertyAccessDenial::PermissionListFiltered:
			return TEXT("is not permitted by the active property allow-list");
		default:
			// Everything else came from the property-flags gate, which shares one message shape.
			return DescribeFlagsDenial(Result.AccessFlags);
		}
	}
#endif // WITH_EDITOR

	TValueOrError<void, FString> CheckCanSetProperty(const UObject* Object, const FProperty* Property)
	{
		using namespace ToolsetErrorReportingPrivate;

#if WITH_EDITOR
		const UE::PropertyEditor::FPropertyAccessResult Result = UE::PropertyEditor::CheckCanSetProperty(Object, Property);
		if (Result.IsAllowed())
		{
			return MakeValue();
		}
		return MakeError(DescribeSetDenial(Result));
#else
		if (!Property)
		{
			return MakeValue();
		}

		const bool bOwnerIsTemplate = Object && PropertyAccessUtil::IsObjectTemplate(Object);
		const EPropertyAccessResultFlags Access = PropertyAccessUtil::CanSetPropertyValue(
			Property, PropertyAccessUtil::EditorReadOnlyFlags, bOwnerIsTemplate);
		if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::PermissionDenied))
		{
			return MakeError(DescribeFlagsDenial(Access));
		}
		return MakeValue();
#endif // WITH_EDITOR
	}
}
