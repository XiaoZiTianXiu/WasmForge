// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetJsonConverterTest.h"

#include "CoreMinimal.h"
#include "FakeConverter.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"

#include "ToolsetRegistry/RaiseScriptError.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	using namespace UE::ToolsetRegistry;

	// Records the Outer it receives via FToolsetJsonImportContext, so tests can verify
	// ToolsetJsonDataToStruct threads its Outer parameter into nested converters. Exposes the
	// protected ToolsetJsonDataToStruct helper directly via a using-declaration.
	class FOuterRecordingConverter : public FToolsetJsonConverter
	{
	public:
		using FToolsetJsonConverter::ToolsetJsonDataToStruct;

		UObject* LastSeenOuter = nullptr;

		virtual FString GetName() const override { return TEXT("OuterRecordingConverter"); }

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override
		{
			return CastField<FFloatProperty>(Property) != nullptr;
		}

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*>) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToDefault(TNotNull<const FProperty*>, const FString&) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToJsonData(TNotNull<FProperty*>, const void*) override { return nullptr; }

		virtual FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
			void* OutValue, const FToolsetJsonImportContext& Context) override
		{
			LastSeenOuter = Context.Outer;
			*static_cast<float*>(OutValue) = JsonValue->AsNumber();
			return FToolsetJsonImportResult::Imported();
		}
	};

	// Imports float properties with a fixed outcome, so tests can check how the import pipeline
	// handles each one. Imported writes ImportedValue; Unhandled leaves the property untouched.
	class FOutcomeConverter : public FToolsetJsonConverter
	{
	public:
		using FToolsetJsonConverter::ToolsetJsonDataToStruct;

		static constexpr float ImportedValue = 1.f;

		explicit FOutcomeConverter(EToolsetJsonImportOutcome InOutcome)
			: Outcome(InOutcome)
		{
		}

		virtual FString GetName() const override { return TEXT("OutcomeConverter"); }

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override
		{
			return CastField<FFloatProperty>(Property) != nullptr;
		}

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*>) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToDefault(TNotNull<const FProperty*>, const FString&) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToJsonData(TNotNull<FProperty*>, const void*) override { return nullptr; }

		virtual FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
			void* OutValue, const FToolsetJsonImportContext& Context) override
		{
			switch (Outcome)
			{
			case EToolsetJsonImportOutcome::Imported:
				*static_cast<float*>(OutValue) = ImportedValue;
				return FToolsetJsonImportResult::Imported();
			case EToolsetJsonImportOutcome::Rejected:
				return FToolsetJsonImportResult::Rejected(TEXT("rejected by the test converter"));
			default:
				return FToolsetJsonImportResult::Unhandled();
			}
		}

	private:
		EToolsetJsonImportOutcome Outcome;
	};

	// Rejects every float value by raising its own script error, then returning a rejection with no
	// reason, so tests can check the import doesn't report a second error on top of it.
	class FSelfRaisingRejectingConverter : public FToolsetJsonConverter
	{
	public:
		virtual FString GetName() const override { return TEXT("SelfRaisingRejectingConverter"); }

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override
		{
			return CastField<FFloatProperty>(Property) != nullptr;
		}

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*>) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToDefault(TNotNull<const FProperty*>, const FString&) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToJsonData(TNotNull<FProperty*>, const void*) override { return nullptr; }

		virtual FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
			void* OutValue, const FToolsetJsonImportContext& Context) override
		{
			RaiseScriptError(TEXT("rejected by the self-raising converter"));
			return FToolsetJsonImportResult::Rejected(FString());
		}
	};

	// A converter for FDelegatingConverterTestStruct that demonstrates the protected helpers:
	// it omits HiddenField entirely and processes the remaining properties through the full
	// ToolsetJson pipeline, so that registered converters (e.g. FToolsetColorConverter) are
	// applied to sub-properties.
	class FDelegatingConverter : public FToolsetJsonConverter
	{
	public:
		virtual FString GetName() const override { return TEXT("DelegatingConverter"); }

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override
		{
			const FStructProperty* StructProp = CastField<FStructProperty>(Property);
			return StructProp &&
				StructProp->Struct == FDelegatingConverterTestStruct::StaticStruct();
		}

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(
			TNotNull<const FProperty*> Property) override
		{
			TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
			Schema->SetStringField(TEXT("type"), TEXT("object"));
			TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();

			for (TFieldIterator<FProperty> It(FDelegatingConverterTestStruct::StaticStruct());
				It; ++It)
			{
				if ((*It)->GetFName() == GET_MEMBER_NAME_CHECKED(
					FDelegatingConverterTestStruct, HiddenField))
				{
					continue;
				}
				FString JsonName = FJsonObjectConverter::StandardizeCase((*It)->GetName());
				Properties->SetObjectField(JsonName, ToolsetPropertyToJsonSchema(*It));
			}

			Schema->SetObjectField(TEXT("properties"), Properties);
			return Schema;
		}

		// This is not exercised in this test.
		virtual TSharedPtr<FJsonValue> PropertyToDefault(
			TNotNull<const FProperty*>, const FString&) override { return nullptr; }

		virtual TSharedPtr<FJsonValue> PropertyToJsonData(
			TNotNull<FProperty*> Property, const void* Value) override
		{
			const FDelegatingConverterTestStruct* Struct =
				static_cast<const FDelegatingConverterTestStruct*>(Value);
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();

			for (TFieldIterator<FProperty> It(FDelegatingConverterTestStruct::StaticStruct());
				It; ++It)
			{
				if ((*It)->GetFName() == GET_MEMBER_NAME_CHECKED(
					FDelegatingConverterTestStruct, HiddenField))
				{
					continue;
				}
				FString JsonName = FJsonObjectConverter::StandardizeCase((*It)->GetName());
				const uint8* SubValue = (*It)->ContainerPtrToValuePtr<uint8>(Struct);
				TSharedPtr<FJsonValue> FieldJson = ToolsetPropertyToJsonData(*It, SubValue);
				if (FieldJson.IsValid())
				{
					JsonObject->SetField(JsonName, FieldJson);
				}
			}

			return MakeShared<FJsonValueObject>(JsonObject);
		}

		virtual FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>& JsonValue, TNotNull<FProperty*> Property,
			void* OutValue, const FToolsetJsonImportContext& Context) override
		{
			TSharedPtr<FJsonObject> JsonObject = JsonValue->AsObject();
			if (!JsonObject.IsValid()) return FToolsetJsonImportResult::Rejected(TEXT("expected a JSON object"));

			FDelegatingConverterTestStruct* Struct =
				static_cast<FDelegatingConverterTestStruct*>(OutValue);

			for (TFieldIterator<FProperty> It(FDelegatingConverterTestStruct::StaticStruct());
				It; ++It)
			{
				if ((*It)->GetFName() == GET_MEMBER_NAME_CHECKED(
					FDelegatingConverterTestStruct, HiddenField))
				{
					continue;
				}
				FString JsonName = FJsonObjectConverter::StandardizeCase((*It)->GetName());
				TSharedPtr<FJsonValue> FieldJson = JsonObject->TryGetField(JsonName);
				if (FieldJson.IsValid())
				{
					uint8* SubValue = (*It)->ContainerPtrToValuePtr<uint8>(Struct);
					ToolsetJsonDataToProperty(FieldJson, *It, SubValue);
				}
			}

			return FToolsetJsonImportResult::Imported();
		}
	};
}

BEGIN_DEFINE_SPEC(FToolsetJsonConverterSpec, "AIAssistant.ToolsetRegistry.ToolsetJsonConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetJsonConverterSpec)

void FToolsetJsonConverterSpec::Define()
{
	It(TEXT("Schema excludes hidden field and applies registered converter to remaining fields"),
		[this]()
	{
		FDelegatingConverter Converter;
		FProperty* StructProp = FDelegatingConverterTestContainer::StaticStruct()
			->FindPropertyByName(TEXT("TestStruct"));
		if (!TestTrue(TEXT("Has property"), StructProp != nullptr)) return;

		TSharedPtr<FJsonObject> Schema = Converter.PropertyToJsonSchema(StructProp);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;

		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("Properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)))
			return;

		TestFalse(TEXT("HiddenField absent"), Properties->Get()->HasField(TEXT("hiddenField")));

		// The color field should carry the FToolsetColorConverter schema (title=LinearColor
		// with rgba components), not the generic FColor struct schema.
		const TSharedPtr<FJsonObject>* ColorSchema = nullptr;
		if (!TestTrue(TEXT("color present"), Properties->Get()->TryGetObjectField(
			TEXT("color"), ColorSchema))) return;

		FString Title;
		TestTrue(TEXT("Color title"), ColorSchema->Get()->TryGetStringField(TEXT("title"), Title));
		TestEqual(TEXT("Color title"), Title, FString(TEXT("LinearColor")));

		const TSharedPtr<FJsonObject>* ColorProperties = nullptr;
		if (!TestTrue(TEXT("Color properties"), ColorSchema->Get()->TryGetObjectField(
			TEXT("properties"), ColorProperties))) return;
		for (const FString& Component : TArray<FString>{ TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") })
		{
			const TSharedPtr<FJsonObject>* ComponentSchema = nullptr;
			TestTrue(*Component, ColorProperties->Get()->TryGetObjectField(Component, ComponentSchema));
		}
	});

	It(TEXT("Data excludes hidden field, applies registered converter, and round-trips correctly"),
		[this]()
	{
		FDelegatingConverter Converter;
		FProperty* StructProp = FDelegatingConverterTestContainer::StaticStruct()
			->FindPropertyByName(TEXT("TestStruct"));
		if (!TestTrue(TEXT("Has property"), StructProp != nullptr)) return;

		FDelegatingConverterTestStruct TestIn;
		TestIn.HiddenField = TEXT("secret");
		TestIn.Color = FColor(10, 20, 30, 40);

		TSharedPtr<FJsonValue> Json = Converter.PropertyToJsonData(StructProp, &TestIn);
		if (!TestTrue(TEXT("Json"), Json.IsValid())) return;

		TSharedPtr<FJsonObject> JsonObject = Json->AsObject();
		if (!TestTrue(TEXT("Json object"), JsonObject.IsValid())) return;

		TestFalse(TEXT("HiddenField absent from data"), JsonObject->HasField(TEXT("hiddenField")));

		// The color should be serialized as RGBA by FToolsetColorConverter, not as a
		// generic FColor.
		TestTrue(TEXT("color present"), JsonObject->HasField(TEXT("color")));

		FDelegatingConverterTestStruct TestOut;
		TestOut.HiddenField = TEXT("untouched");
		FToolsetJsonImportContext Context;
		TestTrue(TEXT("Converted"),
			Converter.JsonDataToProperty(Json, StructProp, &TestOut, Context).Outcome == EToolsetJsonImportOutcome::Imported);

		TestEqual(TEXT("Color"), TestIn.Color, TestOut.Color);
		TestEqual(TEXT("HiddenField unchanged"), TestOut.HiddenField, FString(TEXT("untouched")));
	});

	It(TEXT("ToolsetJsonDataToStruct threads Outer into nested converters"), [this]()
	{
		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		if (!TestNotNull(TEXT("Registry"), Registry)) return;

		TSharedPtr<FOuterRecordingConverter> Converter = MakeShared<FOuterRecordingConverter>();
		Registry->RegisterConverter(Converter);
		ON_SCOPE_EXIT
		{
			Registry->UnregisterConverter(Converter);
		};

		UObject* ExpectedOuter = GetTransientPackage();
		FFakeConverterTest TestStruct;
		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetNumberField(TEXT("testFloat"), 42.0);

		TestTrue(TEXT("Converted"), Converter->ToolsetJsonDataToStruct(
			JsonObject.ToSharedRef(), FFakeConverterTest::StaticStruct(), &TestStruct, nullptr, ExpectedOuter));

		TestEqual(TEXT("TestFloat applied"), TestStruct.TestFloat, 42.f);
		TestEqual(TEXT("Outer propagated to nested converter"), Converter->LastSeenOuter, ExpectedOuter);
	});

	It(TEXT("ToolsetJsonDataToStruct defaults Outer to null when omitted"), [this]()
	{
		FToolsetRegistry* Registry = FToolsetRegistry::Get();
		if (!TestNotNull(TEXT("Registry"), Registry)) return;

		TSharedPtr<FOuterRecordingConverter> Converter = MakeShared<FOuterRecordingConverter>();
		Registry->RegisterConverter(Converter);
		ON_SCOPE_EXIT
		{
			Registry->UnregisterConverter(Converter);
		};

		FFakeConverterTest TestStruct;
		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetNumberField(TEXT("testFloat"), 7.0);

		TestTrue(TEXT("Converted"), Converter->ToolsetJsonDataToStruct(
			JsonObject.ToSharedRef(), FFakeConverterTest::StaticStruct(), &TestStruct));

		TestNull(TEXT("Outer defaults to null"), Converter->LastSeenOuter);
	});

	Describe(TEXT("JsonDataToProperty outcomes"), [this]()
	{
		// Imports {"testFloat": 42} into OutStruct with Converter registered, returning whether the
		// import succeeded and capturing the script error it raised, if any.
		auto ImportTestFloat = [this](const TSharedPtr<FToolsetJsonConverter>& Converter,
			FFakeConverterTest& OutStruct, FString& OutException) -> bool
		{
			FToolsetRegistry* Registry = FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("Registry"), Registry))
			{
				return false;
			}
			Registry->RegisterConverter(Converter);
			ON_SCOPE_EXIT
			{
				Registry->UnregisterConverter(Converter);
			};

			TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetNumberField(TEXT("testFloat"), 42.0);

			bool bConverted = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&bConverted, &JsonObject, &OutStruct]()
			{
				bConverted = FOutcomeConverter::ToolsetJsonDataToStruct(
					JsonObject, FFakeConverterTest::StaticStruct(), &OutStruct);
			});
			OutException = ExceptionHandler.GetException();
			return bConverted;
		};

		It(TEXT("Imported writes the converted value and succeeds"), [this, ImportTestFloat]()
		{
			FFakeConverterTest TestStruct;
			FString Exception;
			TestTrue(TEXT("Converted"), ImportTestFloat(
				MakeShared<FOutcomeConverter>(EToolsetJsonImportOutcome::Imported), TestStruct, Exception));
			TestEqual(TEXT("The converter's value, not the JSON one"), TestStruct.TestFloat, FOutcomeConverter::ImportedValue);
			TestEqual(TEXT("No script error"), Exception, FString());
		});

		It(TEXT("Rejected fails the import and raises its reason once"), [this, ImportTestFloat]()
		{
			FFakeConverterTest TestStruct;
			FString Exception;
			TestFalse(TEXT("Import fails"), ImportTestFloat(
				MakeShared<FOutcomeConverter>(EToolsetJsonImportOutcome::Rejected), TestStruct, Exception));
			TestEqual(TEXT("The reason is the script error"), Exception, FString(TEXT("rejected by the test converter")));
			TestEqual(TEXT("The default import did not run"), TestStruct.TestFloat, 0.f);
		});

		It(TEXT("Unhandled runs the default import instead"), [this, ImportTestFloat]()
		{
			FFakeConverterTest TestStruct;
			FString Exception;
			TestTrue(TEXT("Converted"), ImportTestFloat(
				MakeShared<FOutcomeConverter>(EToolsetJsonImportOutcome::Unhandled), TestStruct, Exception));
			TestEqual(TEXT("The default import's value"), TestStruct.TestFloat, 42.f);
			TestEqual(TEXT("No script error"), Exception, FString());
		});

		It(TEXT("A converter that raises its own error and rejects with no reason fails the import with only that error"), [this, ImportTestFloat]()
		{
			FFakeConverterTest TestStruct;
			FString Exception;
			TestFalse(TEXT("Import fails"), ImportTestFloat(MakeShared<FSelfRaisingRejectingConverter>(), TestStruct, Exception));
			TestEqual(TEXT("Only the converter's own script error"), Exception, FString(TEXT("rejected by the self-raising converter")));
		});
	});
}

#endif
