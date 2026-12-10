// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/UnsupportedSchemaKeywordsTest.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "Tests/ToolCallTestHelpers.h"

TSharedRef<FJsonObject> UUnsupportedSchemaKeywordsTestResult::MakeJsonSchema() const
{
	// "properties.$ref" is a property name and "default" holds a value: neither is a keyword.
	const TCHAR* SchemaText = TEXT(R"json({
		"$id": "urn:test:tree",
		"type": "object",
		"properties": {
			"$ref": { "type": "string" },
			"Nodes": { "type": "array", "items": { "$ref": "#/definitions/Node" } },
			"Either": { "anyOf": [ { "type": "null" }, { "$ref": "#/definitions/Node" } ] }
		},
		"default": { "$ref": "a value" },
		"definitions": { "Node": { "type": "object" } }
	})json");

	TSharedPtr<FJsonObject> Schema;
	FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(SchemaText), Schema);
	return Schema.IsValid() ? Schema.ToSharedRef() : MakeShared<FJsonObject>();
}

TSharedRef<FJsonObject> UCommentedSchemaTestResult::MakeJsonSchema() const
{
	TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("$comment"), TEXT("Names nothing, so nesting can't break it."));
	Schema->SetStringField(TEXT("type"), TEXT("string"));
	return Schema;
}

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FUnsupportedSchemaKeywordsSpec, "AIAssistant.ToolsetRegistry.UnsupportedSchemaKeywords",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FUnsupportedSchemaKeywordsSpec)

void FUnsupportedSchemaKeywordsSpec::Define()
{
	using UE::ToolsetRegistry::TestHelpers::BakeToolEntry;
	using UE::ToolsetRegistry::TestHelpers::TestHasObjectField;

	It(TEXT("Reports each $-keyword and definitions block in a tool schema, with its path, and nothing else"), [this]()
	{
		AddExpectedErrorPlain(TEXT("its tool schema uses outputSchema.properties.returnValue.$id."));
		AddExpectedErrorPlain(TEXT("its tool schema uses outputSchema.properties.returnValue.properties.Nodes.items.$ref."));
		AddExpectedErrorPlain(TEXT("its tool schema uses outputSchema.properties.returnValue.properties.Either.anyOf[1].$ref."));
		AddExpectedErrorPlain(TEXT("its tool schema uses outputSchema.properties.returnValue.definitions."));

		BakeToolEntry(UUnsupportedSchemaKeywordsTestObject::StaticClass(), TEXT("GetTree"));
	});

	It(TEXT("Accepts a parameter whose name matches a keyword"), [this]()
	{
		const FToolsetToolManifestEntry Entry = BakeToolEntry(UUnsupportedSchemaKeywordsTestObject::StaticClass(), TEXT("SetDefinitions"));
		TestHasObjectField(*this, Entry.JsonSchema.Get().GetJsonObject(), TEXT("Tool schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("definitions") });
	});

	It(TEXT("Accepts struct members whose names match keywords, at any depth"), [this]()
	{
		const FToolsetToolManifestEntry Entry = BakeToolEntry(UUnsupportedSchemaKeywordsTestObject::StaticClass(), TEXT("SetStruct"));
		const TSharedPtr<FJsonObject> Schema = Entry.JsonSchema.Get().GetJsonObject();
		TestHasObjectField(*this, Schema, TEXT("Tool schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("value"), TEXT("properties"), TEXT("definitions") });
		TestHasObjectField(*this, Schema, TEXT("Tool schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("value"), TEXT("properties"), TEXT("id") });
		TestHasObjectField(*this, Schema, TEXT("Tool schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("value"), TEXT("properties"), TEXT("inner"), TEXT("properties"), TEXT("definitions") });
	});

	It(TEXT("Accepts $comment"), [this]()
	{
		const FToolsetToolManifestEntry Entry = BakeToolEntry(UUnsupportedSchemaKeywordsTestObject::StaticClass(), TEXT("GetCommented"));
		const TSharedPtr<FJsonObject> ReturnValue = TestHasObjectField(*this, Entry.JsonSchema.Get().GetJsonObject(), TEXT("Tool schema"),
			TArray<FString>{ TEXT("outputSchema"), TEXT("properties"), TEXT("returnValue") });
		TestTrue(TEXT("returnValue keeps its $comment"), ReturnValue.IsValid() && ReturnValue->HasField(TEXT("$comment")));
	});
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
