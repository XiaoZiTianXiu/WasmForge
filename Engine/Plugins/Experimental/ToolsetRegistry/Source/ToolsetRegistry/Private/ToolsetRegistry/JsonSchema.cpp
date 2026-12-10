// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/JsonSchema.h"

#include "Containers/UnrealString.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Misc/AssertionMacros.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"

#include "ToolsetRegistry/ToolsetReference.h"

namespace UE::ToolsetRegistry::Internal
{
	namespace
	{
		const FString JsonSchemaDescriptionFieldName = TEXT("description");
		const FString JsonSchemaTypeFieldName = TEXT("type");
		const FString JsonSchemaPropertiesFieldName = TEXT("properties");

		// Maps JSON library types to valid JSON schema types.
		const struct {
			EJson Type;
			FString Name;
		} JsonSchemaTypeNames[] = {
			{EJson::Array, TEXT("array")},
			{EJson::Boolean, TEXT("boolean")},
			{EJson::Null, TEXT("null")},
			{EJson::Number, TEXT("number")},
			{EJson::Object, TEXT("object")},
			{EJson::String, TEXT("string")},
		};

		// Find a JSON schema type name given a JSON library type.
		FString FindJsonSchemaTypeName(EJson Type)
		{
			check(Type != EJson::None);  // EJson::None is not supported.
			FString Name;
			for (int I = 0; I < UE_ARRAY_COUNT(JsonSchemaTypeNames); ++I)
			{
				const auto& JsonSchemaTypeName = JsonSchemaTypeNames[I];
				if (Type == JsonSchemaTypeName.Type)
				{
					Name = JsonSchemaTypeName.Name;
					break;
				}
			}
			return Name;
		}
	}

	TSharedRef<FJsonObject> CreateJsonSchema(
		const FString& Description, EJson Type,
		const TSharedPtr<FJsonObject> Properties)
	{
		FString TypeName = FindJsonSchemaTypeName(Type);
		check(!TypeName.IsEmpty());
		check(!Properties || Type == EJson::Object);
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		Schema->SetStringField(JsonSchemaDescriptionFieldName, Description);
		Schema->SetStringField(JsonSchemaTypeFieldName, TypeName);
		if (Properties)
		{
			Schema->SetObjectField(JsonSchemaPropertiesFieldName, Properties);
		}
		return Schema;
	}

	TSharedRef<FJsonObject> CreateReferenceJsonSchema(
		TNotNull<const UClass*> ClassType, bool bIsClass, bool bRefPathRequired)
	{
		TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
		FJsonObject::Duplicate(
			FJsonSchemaGenerator::UStructToJsonSchemaObject<FToolsetReference>(), Schema);
		FString TypeInfo = bIsClass ? FString(TEXT("Class@")) : FString();
		TypeInfo += ClassType->GetPathName();
		Schema->SetStringField(TEXT("title"), TypeInfo);

		// The Duplicate above carried FToolsetReference's own struct tooltip in as "description",
		// which in a property's slot shadows what that property documents about itself. Drop it and
		// let the generator merge the property's own description in; "title" still names the type.
		Schema->RemoveField(JsonSchemaDescriptionFieldName);

		// Drop the misleading empty-string default; mirror JsonDataToProperty()'s tolerance for an
		// omitted refPath (instanced edit-in-place, non-function members, Optional params).
		if (const TSharedPtr<FJsonObject>* PropertiesField;
			Schema->TryGetObjectField(JsonSchemaPropertiesFieldName, PropertiesField))
		{
			if (const TSharedPtr<FJsonObject>* RefPathField;
				(*PropertiesField)->TryGetObjectField(TEXT("refPath"), RefPathField))
			{
				(*RefPathField)->RemoveField(TEXT("default"));
			}
			if (bRefPathRequired)
			{
				TArray<TSharedPtr<FJsonValue>> Required;
				Required.Add(MakeShared<FJsonValueString>(TEXT("refPath")));
				Schema->SetArrayField(TEXT("required"), Required);
			}
		}

		return Schema;
	}

}  // namespace UE::ToolsetRegistry::Internal