// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"

#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "ToolsetRegistry/ToolsetJson.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Returns Value with every object key upper-cased, standing in for a cooked build whose FNames
	// registered with different casing than the properties declare.
	TSharedPtr<FJsonValue> UpperCaseKeys(const TSharedPtr<FJsonValue>& Value)
	{
		if (Value->Type == EJson::Array)
		{
			TArray<TSharedPtr<FJsonValue>> Elements;
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				Elements.Add(UpperCaseKeys(Element));
			}
			return MakeShared<FJsonValueArray>(MoveTemp(Elements));
		}
		if (Value->Type != EJson::Object)
		{
			return Value;
		}
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		for (const auto& Field : Value->AsObject()->Values)
		{
			Object->SetField(FString(*Field.Key).ToUpper(), UpperCaseKeys(Field.Value));
		}
		return MakeShared<FJsonValueObject>(Object);
	}
}

BEGIN_DEFINE_SPEC(
	FToolsetRegistryJsonConversionSpec,
	"AIAssistant.ToolsetRegistry.JsonConversionTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetRegistryJsonConversionSpec)

void FToolsetRegistryJsonConversionSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;

	Describe(TEXT("JsonStringToJsonObject"), [this]()
	{
		It(TEXT("should return no object from an empty string"), [this]()
		{
			TSharedPtr<FJsonObject> JsonObject = JsonStringToJsonObject(TEXT(""));
			TestFalse(TEXT("IsValid"), JsonObject.IsValid());
		});

		It(TEXT("should return no object given an invalid string"), [this]()
		{
			TSharedPtr<FJsonObject> JsonObject =
				JsonStringToJsonObject(TEXT(R"json("a_value")json"));
			TestFalse(TEXT("IsValid"), JsonObject.IsValid());
		});

		It(TEXT("should return an object from a valid object string"), [this]()
		{
			TSharedPtr<FJsonObject> JsonObject =
				JsonStringToJsonObject(TEXT(R"json({"hello": "world"})json"));
			if (!TestTrue(TEXT("IsValid"), JsonObject.IsValid())) return;
			
			TSharedPtr<FJsonValue> JsonValue = JsonObject->TryGetField(TEXT("hello"));
			if (!TestTrue(TEXT("Has 'hello' field"), JsonValue.IsValid())) return;

			TestEqual(TEXT("Field value"), JsonValue->AsString(), TEXT("world"));
		});
	});

	Describe(TEXT("JsonObjectOrEmpty"), [this]()
	{
		It(TEXT("Should return an existing object when provided an object"), [this]()
		{
			TSharedPtr<FJsonObject> JsonObject =
				JsonStringToJsonObject(TEXT(R"json({"hello": "world"})json"));
			TestEqual(TEXT("Json object"), &JsonObjectOrEmpty(JsonObject).Get(), JsonObject.Get());
		});

		It(TEXT("Should return an empty when provided no object"), [this]()
		{
			TSharedRef<FJsonObject> JsonObject = JsonObjectOrEmpty(TSharedPtr<FJsonObject>());
			TestTrue(TEXT("Json object with no values"), JsonObject->Values.IsEmpty());
		});
	});

	Describe(TEXT("JsonStringToJsonValue"), [this]()
	{
		It(TEXT("should return no value from an empty string"), [this]()
		{
			TSharedPtr<FJsonValue> JsonValue = JsonStringToJsonValue(TEXT(""));
			TestFalse(TEXT("IsValid"), JsonValue.IsValid());
		});

		It(TEXT("should return no value given an invalid string"), [this]()
		{
			TSharedPtr<FJsonValue> JsonValue =
				JsonStringToJsonValue(TEXT(R"json(a_value)json"));
			TestFalse(TEXT("IsValid"), JsonValue.IsValid());
		});

		It(TEXT("should return a value from a valid value string"), [this]()
		{
			TSharedPtr<FJsonValue> JsonValue =
				JsonStringToJsonValue(TEXT(R"json("hello")json"));
			if (!TestTrue(TEXT("IsValid"), JsonValue.IsValid())) return;
			TestEqual(TEXT("Value"), JsonValue->AsString(), TEXT("hello"));
		});
	});

	Describe(TEXT("JsonToString"), [this]()
	{
		It(TEXT("should return an empty object string from an empty object"), [this]()
		{
			TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			TestEqual(
				TEXT("No JSON object"), JsonToString(JsonObject), TEXT("{}"));
		});

		It(TEXT("should return a JSON object string from a JSON object"), [this]()
		{
			TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetStringField(TEXT("hello"), TEXT("world"));
			TestEqual(
				TEXT("JSON object"),
				JsonToString(JsonObject),
				TEXT(R"json({"hello":"world"})json"));
		});

		It(TEXT("should return a string value from a JSON value string"), [this]()
		{
			TSharedRef<FJsonValue> JsonValue = MakeShared<FJsonValueString>(TEXT("yo"));
			TestEqual(
				TEXT("JSON object"),
				JsonToString(JsonValue),
				FString::Printf(TEXT(R"json("%s")json"), *JsonValue->AsString()));
		});

		It(TEXT("should return an null string from a null JSON value"), [this]()
		{
			TSharedRef<FJsonValue> JsonValue = MakeShared<FJsonValueNull>();
			TestEqual(
				TEXT("JSON object"),
				JsonToString(JsonValue),
				TEXT("null"));
		});
	});

	Describe(TEXT("RestoreSchemaKeyCase"), [this]()
	{
		const auto Restore = [](const TCHAR* Json, const TCHAR* Schema)
		{
			return JsonToString(RestoreSchemaKeyCase(JsonStringToJsonValue(Json), JsonStringToJsonObject(Schema)).ToSharedRef());
		};

		It(TEXT("should restore the declared casing of nested struct keys"), [this, Restore]()
		{
			TestEqual(
				TEXT("Restored"),
				Restore(
					TEXT(R"json({"returnValue":{"image":{"mimetype":"image/png","data":"iVBORw0KGgo="},"width":1280,"metaData":{"path":"GameViewport"}}})json"),
					TEXT(R"json({"type":"object","properties":{"returnValue":{"type":"object","properties":{
						"image":{"type":"object","properties":{"mimeType":{"type":"string"},"data":{"type":"string"}}},
						"width":{"type":"integer"},
						"metadata":{"type":"object","properties":{"path":{"type":"string"}}}}}}})json")),
				TEXT(R"json({"returnValue":{"image":{"mimeType":"image/png","data":"iVBORw0KGgo="},"width":1280,"metadata":{"path":"GameViewport"}}})json"));
		});

		It(TEXT("should restore keys inside every array element"), [this, Restore]()
		{
			TestEqual(
				TEXT("Restored"),
				Restore(
					TEXT(R"json([{"uniqueid":"A","displayname":"B"},{"UniqueId":"C","displayName":"D"}])json"),
					TEXT(R"json({"type":"array","items":{"type":"object","properties":{"uniqueId":{"type":"string"},"displayName":{"type":"string"}}}})json")),
				TEXT(R"json([{"uniqueId":"A","displayName":"B"},{"uniqueId":"C","displayName":"D"}])json"));
		});

		It(TEXT("should keep map keys as they are and restore keys inside map values"), [this, Restore]()
		{
			TestEqual(
				TEXT("Restored"),
				Restore(
					TEXT(R"json({"/Script/Foo.MixedCaseKey":{"Instructions":"x"}})json"),
					TEXT(R"json({"type":"object","additionalProperties":{"type":"object","properties":{"instructions":{"type":"string"}}}})json")),
				TEXT(R"json({"/Script/Foo.MixedCaseKey":{"instructions":"x"}})json"));
		});

		It(TEXT("should keep map keys that match a property name and still restore property keys"), [this, Restore]()
		{
			TestEqual(
				TEXT("Restored"),
				Restore(
					TEXT(R"json({"Width":1,"Skills":{"WIDTH":{"INSTRUCTIONS":"a"},"Instructions":{"Width":"b"}}})json"),
					TEXT(R"json({"type":"object","properties":{
						"width":{"type":"integer"},
						"skills":{"type":"object","additionalProperties":{"type":"object","properties":{"instructions":{"type":"string"},"width":{"type":"string"}}}}}})json")),
				TEXT(R"json({"width":1,"skills":{"WIDTH":{"instructions":"a"},"Instructions":{"width":"b"}}})json"));
		});

		It(TEXT("should keep keys the schema does not declare"), [this, Restore]()
		{
			TestEqual(
				TEXT("Restored"),
				Restore(
					TEXT(R"json({"Extra":1,"Width":2})json"),
					TEXT(R"json({"type":"object","properties":{"width":{"type":"integer"}}})json")),
				TEXT(R"json({"Extra":1,"width":2})json"));
		});

		It(TEXT("should return the value itself when there is no schema"), [this]()
		{
			const TSharedPtr<FJsonValue> Value = JsonStringToJsonValue(TEXT(R"json({"ReturnValue":1})json"));
			TestTrue(TEXT("Same value"), RestoreSchemaKeyCase(Value, nullptr) == Value);
		});

		It(TEXT("should restore FToolsetImage keys against the generated schema"), [this]()
		{
			using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

			FToolsetImage Image;
			Image.MimeType = TEXT("image/png");
			Image.Data = TEXT("iVBORw0KGgo=");
			Image.FOVDegrees = 90.0f;
			Image.Label = TEXT("GameViewport");
			const TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetImage::StaticStruct(), &Image);
			const TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetImage::StaticStruct());
			if (!TestTrue(TEXT("Data"), Data.IsValid()) || !TestTrue(TEXT("Schema"), Schema.IsValid()))
			{
				return;
			}

			const TSharedRef<FJsonValue> Expected = MakeShared<FJsonValueObject>(Data);
			TestEqual(
				TEXT("Restored"),
				JsonToString(RestoreSchemaKeyCase(UpperCaseKeys(Expected), Schema).ToSharedRef()),
				JsonToString(Expected));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS