// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GuidConverterTest.h"

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

#include "ToolsetRegistry/JsonSchema.h"
#include "ToolsetRegistry/JsonValueOrError.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "Tests/ToolCallTestHelpers.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace
{
	const FGuid SampleGuid(0xE05FCC13, 0x4D379D7A, 0xE2388385, 0x9F29AD74);
	const FString SampleHyphenated(TEXT("E05FCC13-4D37-9D7A-E238-83859F29AD74"));
	const FString SampleLowercase(TEXT("e05fcc13-4d37-9d7a-e238-83859f29ad74"));
	const FString ZeroHyphenated(TEXT("00000000-0000-0000-0000-000000000000"));
}

BEGIN_DEFINE_SPEC(FToolsetGuidConverterSpec, "AIAssistant.ToolsetRegistry.GuidConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetGuidConverterSpec)

void FToolsetGuidConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	It("Leaves an FGuid property's description to the property itself", [this]()
	{
		UStruct* Struct = FGuidConverterTest::StaticStruct();

		// Undocumented: no prose stand-in, since "pattern" already states the format.
		const TSharedPtr<FJsonObject> Undocumented =
			PropertyToJsonSchema(Struct->FindPropertyByName("TestGuid"));
		if (!TestTrue("Schema", Undocumented.IsValid()))
		{
			return;
		}
		TestFalse("No description", Undocumented->HasField(TEXT("description")));
		TestTrue("Has pattern", Undocumented->HasField(TEXT("pattern")));

		// Documented: the authored text reaches the schema instead of being shadowed.
		const TSharedPtr<FJsonObject> Documented =
			StructToJsonSchema(FGuidConverterTest::StaticStruct(), false);
		if (!TestTrue("Struct schema", Documented.IsValid()))
		{
			return;
		}
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!(TestTrue("properties", Documented->TryGetObjectField(TEXT("properties"), Properties)) &&
			Properties))
		{
			return;
		}
		const TSharedPtr<FJsonObject>* DocumentedGuid = nullptr;
		if (TestTrue("testDocumentedGuid",
			(*Properties)->TryGetObjectField(TEXT("testDocumentedGuid"), DocumentedGuid)) && DocumentedGuid)
		{
			FString Description;
			TestTrue("Has description", (*DocumentedGuid)->TryGetStringField(TEXT("description"), Description));
			TestEqual("Description", Description, FString(TEXT("TestDocumentedGuidDesc")));
		}
	});

	It("Publishes a string-typed schema for FGuid properties", [this]()
	{
		UStruct* Struct = FGuidConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestGuid");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Property);
		if (!TestTrue("Schema", Schema.IsValid()))
		{
			return;
		}

		FString Type;
		TestTrue("Type", Schema->TryGetStringField(TEXT("type"), Type));
		TestEqual("Type", Type, FString(TEXT("string")));

		TestFalse("NoProperties", Schema->HasField(TEXT("properties")));

		// No "description": the pattern below already states the format machine-readably.
		TestFalse("NoDescription", Schema->HasField(TEXT("description")));

		FString Pattern;
		TestTrue("Pattern", Schema->TryGetStringField(TEXT("pattern"), Pattern));
		TestFalse("PatternNonEmpty", Pattern.IsEmpty());
	});

	It("Serializes FGuid as a lowercase hyphenated string", [this]()
	{
		UStruct* Struct = FGuidConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestGuid");

		FGuidConverterTest TestIn;
		TestIn.TestGuid = SampleGuid;

		const TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestGuid);
		if (!TestTrue("OutJson", OutJson.IsValid()))
		{
			return;
		}

		TestEqual("Type", static_cast<int32>(OutJson->Type), static_cast<int32>(EJson::String));
		TestEqual("Value", OutJson->AsString(), SampleLowercase);
	});

	It("Round-trips FGuid through JSON", [this]()
	{
		UStruct* Struct = FGuidConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestGuid");

		FGuidConverterTest TestIn;
		TestIn.TestGuid = SampleGuid;

		const TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestGuid);

		FGuidConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestGuid));
		TestEqual("GuidCheck", TestOut.TestGuid, TestIn.TestGuid);
	});

	It("Rejects the un-hyphenated form", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			TEXT(R"({"testGuid": "E05FCC134D379D7AE23883859F29AD74"})"));

		TestTrue("Should have error", Result.HasError());
	});

	It("Rejects the brace-wrapped form", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			FString::Printf(TEXT(R"({"testGuid": "{%s}"})"), *SampleHyphenated));

		TestTrue("Should have error", Result.HasError());
	});

	It("Rejects non-string JSON input", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			TEXT(R"({"testGuid": 42})"));

		TestTrue("Should have error", Result.HasError());

		FProperty* Property = FGuidConverterTest::StaticStruct()->FindPropertyByName("TestGuid");
		FGuidConverterTest TestOut;
		TestFalse("Import is rejected", JsonDataToProperty(MakeShared<FJsonValueNumber>(42), Property, &TestOut.TestGuid));
	});

	It("Rejects malformed string input", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			TEXT(R"({"testGuid": "not-a-guid"})"));

		TestTrue("Should have error", Result.HasError());

		FProperty* Property = FGuidConverterTest::StaticStruct()->FindPropertyByName("TestGuid");
		FGuidConverterTest TestOut;
		TestFalse("Import is rejected", JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("not-a-guid")), Property, &TestOut.TestGuid));
	});

	It("Accepts uppercase hyphenated GUID via tool call", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			FString::Printf(TEXT(R"({"testGuid": "%s"})"), *SampleHyphenated));

		TestFalse("Should not have error", Result.HasError());
	});

	It("Accepts lowercase hyphenated GUID via tool call", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			FString::Printf(TEXT(R"({"testGuid": "%s"})"), *SampleHyphenated.ToLower()));

		TestFalse("Should not have error", Result.HasError());
	});

	It("Rejects 36-char hyphenated input with non-hex characters", [this]()
	{
		TObjectPtr<UGuidConverterTestObject> TestObject = NewObject<UGuidConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result = UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
			TestObject, TEXT("TestGuidParam"),
			TEXT(R"({"testGuid": "XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX"})"));

		TestTrue("Should have error", Result.HasError());
	});

	It("Converts a struct derived from FGuid that adds nothing as a GUID string", [this]()
	{
		FProperty* Property = FGuidConverterTest::StaticStruct()->FindPropertyByName("TestTypedId");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Property);
		if (!TestTrue("Schema", Schema.IsValid()))
		{
			return;
		}
		FString Type;
		TestTrue("Type", Schema->TryGetStringField(TEXT("type"), Type));
		TestEqual("Type", Type, FString(TEXT("string")));
		TestFalse("NoProperties", Schema->HasField(TEXT("properties")));

		FGuidConverterTest TestIn;
		static_cast<FGuid&>(TestIn.TestTypedId) = SampleGuid;
		const TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestTypedId);
		if (!TestTrue("OutJson", OutJson.IsValid()))
		{
			return;
		}
		TestEqual("Value", OutJson->AsString(), SampleLowercase);

		FGuidConverterTest TestOut;
		TestTrue("Import", JsonDataToProperty(OutJson, Property, &TestOut.TestTypedId));
		TestEqual("Round trip", static_cast<const FGuid&>(TestOut.TestTypedId), SampleGuid);
	});

	It("Leaves a struct derived from FGuid with members of its own to the default conversion", [this]()
	{
		FProperty* Property = FGuidConverterTest::StaticStruct()->FindPropertyByName("TestExtendedGuid");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Property);
		if (!TestTrue("Schema", Schema.IsValid()))
		{
			return;
		}
		FString Type;
		TestTrue("Type", Schema->TryGetStringField(TEXT("type"), Type));
		TestEqual("Type", Type, FString(TEXT("object")));
	});

	It("Can read FGuid default in UFunction inputSchema", [this]()
	{
		UFunction* FunctionPtr = UGuidConverterTestObject::StaticClass()->FindFunctionByName("TestDefault");
		const TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FunctionPtr);
		if (!TestTrue("Schema", Schema.IsValid()))
		{
			return;
		}

		const TSharedPtr<FJsonObject>* InputSchema = nullptr;
		if (!(TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) && InputSchema))
		{
			return;
		}

		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!(TestTrue("Properties", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties)) && Properties))
		{
			return;
		}

		const TSharedPtr<FJsonObject>* TestGuidSchema = nullptr;
		if (!(TestTrue("testGuid", Properties->Get()->TryGetObjectField(TEXT("testGuid"), TestGuidSchema)) && TestGuidSchema))
		{
			return;
		}

		FString Type;
		TestTrue("Type", TestGuidSchema->Get()->TryGetStringField(TEXT("type"), Type));
		TestEqual("Type", Type, FString(TEXT("string")));

		FString Default;
		TestTrue("Default", TestGuidSchema->Get()->TryGetStringField(TEXT("default"), Default));
		TestEqual("Default", Default, ZeroHyphenated);
	});
}

#endif
