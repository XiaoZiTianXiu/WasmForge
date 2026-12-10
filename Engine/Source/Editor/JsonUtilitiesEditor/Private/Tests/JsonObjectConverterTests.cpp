// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonObjectConverterTests.h"

#include "CoreMinimal.h"
#include "JsonObjectConverter.h"
#include "JsonSchema/JsonSchemaGenerator.h"
#include "Math/TwoVectors.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"

#if WITH_DEV_AUTOMATION_TESTS

//
// Raw FJsonObjectConverter path
//
// These tests exercise FJsonObjectConverter::JsonObjectToUStruct and UStructToJsonObject
// directly, with no custom import/export callback in the path. The goal is to characterise
// what the generic converter natively handles across its main property-type branches and
// the major behaviors layered on top: primitives, containers, polymorphic FInstancedStruct,
// property-flag filtering, missing-field handling, and the full instanced-subobject story
// (direct UObject*, direct TArray, struct-nested TArray, recursive ownership).
//
// Many import tests assert "Outer is the top UObject" — if that fails the converter has
// parked the new subobject under GetTransientPackage() and the inline-ownership contract
// is broken.
//
namespace
{
	template <typename StructType>
	TSharedRef<FJsonObject> ExportOmittingDefaults(
		FAutomationTestBase& Test,
		const StructType& Source,
		const FJsonObjectConverter::CustomExportCallback* ExportCb = nullptr)
	{
		TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		Test.TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(
			StructType::StaticStruct(), &Source, Json, 0, 0, ExportCb,
			EJsonObjectConversionFlags::OmitStructMemberDefaults));
		return Json;
	}

	/** The object at Path below Root, or null. */
	TSharedPtr<FJsonObject> FindObject(const TSharedPtr<FJsonObject>& Root, TArrayView<const TCHAR* const> Path)
	{
		TSharedPtr<FJsonObject> Current = Root;
		for (const TCHAR* Field : Path)
		{
			const TSharedPtr<FJsonObject>* Child = nullptr;
			if (!Current || !Current->TryGetObjectField(Field, Child))
			{
				return nullptr;
			}
			Current = *Child;
		}
		return Current;
	}

	/** Whether a schema object lists Name as required. */
	bool IsRequired(const TSharedPtr<FJsonObject>& Schema, const TCHAR* Name)
	{
		const TArray<TSharedPtr<FJsonValue>>* Required = nullptr;
		return Schema && Schema->TryGetArrayField(TEXT("required"), Required) &&
			Required->ContainsByPredicate([Name](const TSharedPtr<FJsonValue>& Value) { return Value->AsString() == Name; });
	}
}

BEGIN_DEFINE_SPEC(FJsonObjectConverterSpec,
	"System.Engine.JsonUtilities.JsonObjectConverter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FJsonObjectConverterSpec)

void FJsonObjectConverterSpec::Define()
{
	Describe("Primitive properties", [this]()
	{
		It("Round-trip preserves every primitive type", [this]()
		{
			FJsonObjectConverterPrimitives Source;
			Source.TestBool = true;
			Source.TestInt32 = -42;
			Source.TestInt64 = 9876543210LL;
			Source.TestFloat = 3.14f;
			Source.TestDouble = 2.71828;
			Source.TestString = TEXT("hello \"world\"");
			Source.TestName = TEXT("SomeName");
			Source.TestEnum = EJsonObjectConverterTestEnum::Beta;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPrimitives::StaticStruct(), &Source, Json));

			FJsonObjectConverterPrimitives Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target));

			TestEqual("Bool", Target.TestBool, Source.TestBool);
			TestEqual("Int32", Target.TestInt32, Source.TestInt32);
			TestEqual("Int64", Target.TestInt64, Source.TestInt64);
			TestEqual("Float", Target.TestFloat, Source.TestFloat);
			TestEqual("Double", Target.TestDouble, Source.TestDouble);
			TestEqual("String", Target.TestString, Source.TestString);
			TestEqual("Name", Target.TestName, Source.TestName);
			TestTrue("Enum", Target.TestEnum == Source.TestEnum);
		});

		It("Emits property names as camelCase, not PascalCase", [this]()
		{
			// FJsonObject::HasField is case-INsensitive (FSharedString keys compare with
			// ESearchCase::IgnoreCase), so we cannot tell the cases apart through HasField.
			// Serialize to a raw JSON string instead and inspect the literal key.
			FJsonObjectConverterPrimitives Source;
			Source.TestInt32 = 7;

			FString OutString;
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObjectString(FJsonObjectConverterPrimitives::StaticStruct(), &Source, OutString));

			TestTrue("camelCase key in serialized JSON", OutString.Contains(TEXT("\"testInt32\""), ESearchCase::CaseSensitive));
			TestFalse("PascalCase key not in serialized JSON", OutString.Contains(TEXT("\"TestInt32\""), ESearchCase::CaseSensitive));
		});

		It("Exports enums as their authored string name", [this]()
		{
			FJsonObjectConverterPrimitives Source;
			Source.TestEnum = EJsonObjectConverterTestEnum::Gamma;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPrimitives::StaticStruct(), &Source, Json));

			FString EnumStr;
			TestTrue("testEnum is a string", Json->TryGetStringField(TEXT("testEnum"), EnumStr));
			TestEqual("Enum value matches", EnumStr, FString(TEXT("Gamma")));
		});
	});

	Describe("Containers", [this]()
	{
		It("TArray<int32> round-trips with order preserved", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestIntArray = { 10, 20, 30, 40 };

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			TestTrue("Array matches Source", Target.TestIntArray == Source.TestIntArray);
		});

		It("Empty TArray round-trips as empty", [this]()
		{
			FJsonObjectConverterContainers Source;
			// TestIntArray left empty.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			Target.TestIntArray.Add(999); // pre-populate so we can confirm import resets it
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			TestEqual("Array empty after import", Target.TestIntArray.Num(), 0);
		});

		It("TSet<FString> round-trips", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestStringSet.Add(TEXT("alpha"));
			Source.TestStringSet.Add(TEXT("beta"));
			Source.TestStringSet.Add(TEXT("gamma"));

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestEqual("Set size", Target.TestStringSet.Num(), 3))
			{
				return;
			}
			TestTrue("Contains alpha", Target.TestStringSet.Contains(TEXT("alpha")));
			TestTrue("Contains beta", Target.TestStringSet.Contains(TEXT("beta")));
			TestTrue("Contains gamma", Target.TestStringSet.Contains(TEXT("gamma")));
		});

		It("TMap<FString, int32> round-trips with keys and values preserved", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestStringMap.Add(TEXT("one"), 1);
			Source.TestStringMap.Add(TEXT("two"), 2);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestEqual("Map size", Target.TestStringMap.Num(), 2))
			{
				return;
			}
			TestEqual("Value for 'one'", Target.TestStringMap.FindRef(TEXT("one")), 1);
			TestEqual("Value for 'two'", Target.TestStringMap.FindRef(TEXT("two")), 2);
		});

		It("TMap<FName, int32> round-trips", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestNameMap.Add(FName(TEXT("Foo")), 100);
			Source.TestNameMap.Add(FName(TEXT("Bar")), 200);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestEqual("Map size", Target.TestNameMap.Num(), 2))
			{
				return;
			}
			TestEqual("Value for 'Foo'", Target.TestNameMap.FindRef(FName(TEXT("Foo"))), 100);
			TestEqual("Value for 'Bar'", Target.TestNameMap.FindRef(FName(TEXT("Bar"))), 200);
		});

		It("TMap<FTopLevelAssetPath, int32> round-trips with keys saved as strings", [this]()
		{
			const FTopLevelAssetPath PathA(TEXT("/Game/Foo"), TEXT("Alpha"));
			const FTopLevelAssetPath PathB(TEXT("/Script/Engine"), TEXT("Beta"));

			FJsonObjectConverterContainers Source;
			Source.TestTopLevelAssetPathMap.Add(PathA, 100);
			Source.TestTopLevelAssetPathMap.Add(PathB, 200);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			const TSharedPtr<FJsonObject>* MapJson = nullptr;
			if (TestTrue("Map exported as object", Json->TryGetObjectField(TEXT("testTopLevelAssetPathMap"), MapJson)))
			{
				TestTrue("Key A is the path string", (*MapJson)->HasField(TEXT("/Game/Foo.Alpha")));
				TestTrue("Key B is the path string", (*MapJson)->HasField(TEXT("/Script/Engine.Beta")));
			}

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestEqual("Map size", Target.TestTopLevelAssetPathMap.Num(), 2))
			{
				return;
			}
			TestEqual("Value for PathA", Target.TestTopLevelAssetPathMap.FindRef(PathA), 100);
			TestEqual("Value for PathB", Target.TestTopLevelAssetPathMap.FindRef(PathB), 200);
		});

		It("TMap<FSoftObjectPath, int32> round-trips with keys saved as strings", [this]()
		{
			const FSoftObjectPath PathA(TEXT("/Game/Foo.Alpha"));
			const FSoftObjectPath PathB(TEXT("/Script/Engine.Beta:SubObject"));

			FJsonObjectConverterContainers Source;
			Source.TestSoftObjectPathMap.Add(PathA, 100);
			Source.TestSoftObjectPathMap.Add(PathB, 200);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			const TSharedPtr<FJsonObject>* MapJson = nullptr;
			if (TestTrue("Map exported as object", Json->TryGetObjectField(TEXT("testSoftObjectPathMap"), MapJson)))
			{
				TestTrue("Key A is the path string", (*MapJson)->HasField(TEXT("/Game/Foo.Alpha")));
				TestTrue("Key B is the path string", (*MapJson)->HasField(TEXT("/Script/Engine.Beta:SubObject")));
			}

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestEqual("Map size", Target.TestSoftObjectPathMap.Num(), 2))
			{
				return;
			}
			TestEqual("Value for PathA", Target.TestSoftObjectPathMap.FindRef(PathA), 100);
			TestEqual("Value for PathB", Target.TestSoftObjectPathMap.FindRef(PathB), 200);
		});

		It("TOptional<int32> with a set value round-trips", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestOptionalInt = 555;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestTrue("Optional is set on target", Target.TestOptionalInt.IsSet()))
			{
				return;
			}
			TestEqual("Optional value", Target.TestOptionalInt.GetValue(), 555);
		});

		It("TOptional<int32> left unset is omitted from JSON", [this]()
		{
			FJsonObjectConverterContainers Source;
			// TestOptionalInt left unset.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			TestFalse("Unset optional is absent from JSON", Json->HasField(TEXT("testOptionalInt")));
		});

		It("TOptional<TArray<FString>> with values round-trips", [this]()
		{
			// An optional wrapping a container is detected via its wrapped value property, not
			// the FOptionalProperty wrapper itself. Multiple elements pin that every element gets
			// converted, not just the first.
			FJsonObjectConverterContainers Source;
			Source.TestOptionalStringArray = TArray<FString>{ TEXT("alpha"), TEXT("beta") };

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestTrue("Optional is set on target", Target.TestOptionalStringArray.IsSet()))
			{
				return;
			}
			TestTrue("Array matches Source", Target.TestOptionalStringArray.GetValue() == Source.TestOptionalStringArray.GetValue());
		});

		It("TOptional<TArray<FString>> explicitly set to empty round-trips as set", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestOptionalStringArray = TArray<FString>{};

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestTrue("Optional is set on target", Target.TestOptionalStringArray.IsSet()))
			{
				return;
			}
			TestEqual("Array is empty", Target.TestOptionalStringArray.GetValue().Num(), 0);
		});

		It("TOptional<TArray<FString>> left unset is omitted from JSON", [this]()
		{
			FJsonObjectConverterContainers Source;
			// TestOptionalStringArray left unset.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			TestFalse("Unset optional is absent from JSON", Json->HasField(TEXT("testOptionalStringArray")));

			FJsonObjectConverterContainers Target;
			Target.TestOptionalStringArray = TArray<FString>{ TEXT("preset") }; // pre-populate so we can confirm import leaves it untouched
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));
			TestTrue("Missing field leaves the existing value untouched", Target.TestOptionalStringArray.IsSet());
		});

		It("TOptional<TArray<FString>> explicit JSON null clears a previously-set value", [this]()
		{
			// JsonObjectToUStruct skips null fields entirely, so this calls JsonValueToUProperty
			// directly to reach the null-vs-array dispatch.
			FProperty* Property = FJsonObjectConverterContainers::StaticStruct()->FindPropertyByName(TEXT("TestOptionalStringArray"));
			if (!TestNotNull("Property found", Property))
			{
				return;
			}

			FJsonObjectConverterContainers Target;
			Target.TestOptionalStringArray = TArray<FString>{ TEXT("preset") }; // pre-populate so we can confirm null clears it
			void* ValuePtr = Property->ContainerPtrToValuePtr<void>(&Target);

			TestTrue("Import", FJsonObjectConverter::JsonValueToUProperty(MakeShared<FJsonValueNull>(), Property, ValuePtr));
			TestFalse("Explicit null unsets the optional", Target.TestOptionalStringArray.IsSet());
		});

		It("TOptional<TSet<FString>> with values round-trips", [this]()
		{
			FJsonObjectConverterContainers Source;
			Source.TestOptionalStringSet = TSet<FString>{ TEXT("alpha"), TEXT("beta") };

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestTrue("Optional is set on target", Target.TestOptionalStringSet.IsSet()))
			{
				return;
			}
			if (!TestEqual("Set size", Target.TestOptionalStringSet.GetValue().Num(), 2))
			{
				return;
			}
			TestTrue("Contains alpha", Target.TestOptionalStringSet.GetValue().Contains(TEXT("alpha")));
			TestTrue("Contains beta", Target.TestOptionalStringSet.GetValue().Contains(TEXT("beta")));
		});

		It("TOptional<TSet<FString>> explicit JSON null clears a previously-set value", [this]()
		{
			// See the TOptional<TArray<FString>> null test above for why this goes through
			// JsonValueToUProperty directly rather than JsonObjectToUStruct.
			FProperty* Property = FJsonObjectConverterContainers::StaticStruct()->FindPropertyByName(TEXT("TestOptionalStringSet"));
			if (!TestNotNull("Property found", Property))
			{
				return;
			}

			FJsonObjectConverterContainers Target;
			Target.TestOptionalStringSet = TSet<FString>{ TEXT("preset") }; // pre-populate so we can confirm null clears it
			void* ValuePtr = Property->ContainerPtrToValuePtr<void>(&Target);

			TestTrue("Import", FJsonObjectConverter::JsonValueToUProperty(MakeShared<FJsonValueNull>(), Property, ValuePtr));
			TestFalse("Explicit null unsets the optional", Target.TestOptionalStringSet.IsSet());
		});

		It("TOptional<TMap<FString, int32>> with values round-trips", [this]()
		{
			// A map's JSON representation is an object, never a JSON array, so it was never routed
			// through the array/set dispatch that TOptional<TArray>/TOptional<TSet> hit. This pins
			// that the already-correct behavior stays correct.
			FJsonObjectConverterContainers Source;
			Source.TestOptionalStringMap = TMap<FString, int32>{ { TEXT("one"), 1 }, { TEXT("two"), 2 } };

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterContainers::StaticStruct(), &Source, Json));

			FJsonObjectConverterContainers Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterContainers::StaticStruct(), &Target));

			if (!TestTrue("Optional is set on target", Target.TestOptionalStringMap.IsSet()))
			{
				return;
			}
			if (!TestEqual("Map size", Target.TestOptionalStringMap.GetValue().Num(), 2))
			{
				return;
			}
			TestEqual("Value for 'one'", Target.TestOptionalStringMap.GetValue().FindRef(TEXT("one")), 1);
			TestEqual("Value for 'two'", Target.TestOptionalStringMap.GetValue().FindRef(TEXT("two")), 2);
		});
	});

	Describe("Polymorphic FInstancedStruct", [this]()
	{
		It("Export emits a _structType discriminator with the script struct's path name", [this]()
		{
			FJsonObjectConverterInstancedStructHolder Source;
			Source.Instance.InitializeAs<FJsonObjectConverterInstancedPayload>();
			FJsonObjectConverterInstancedPayload& Payload = Source.Instance.GetMutable<FJsonObjectConverterInstancedPayload>();
			Payload.Value = 42;
			Payload.Tag = TEXT("hello");

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterInstancedStructHolder::StaticStruct(), &Source, Json));

			const TSharedPtr<FJsonObject>* InstanceObj = nullptr;
			if (!TestTrue("instance is a JSON object", Json->TryGetObjectField(TEXT("instance"), InstanceObj)))
			{
				return;
			}
			FString StructType;
			TestTrue("_structType present", (*InstanceObj)->TryGetStringField(TEXT("_structType"), StructType));
			TestEqual("_structType matches payload path", StructType, FJsonObjectConverterInstancedPayload::StaticStruct()->GetPathName());

			int32 ExportedValue = 0;
			TestTrue("value emitted", (*InstanceObj)->TryGetNumberField(TEXT("value"), ExportedValue));
			TestEqual("value matches", ExportedValue, 42);
		});

		It("Round-trip preserves the polymorphic payload's fields", [this]()
		{
			FJsonObjectConverterInstancedStructHolder Source;
			Source.Instance.InitializeAs<FJsonObjectConverterInstancedPayload>();
			Source.Instance.GetMutable<FJsonObjectConverterInstancedPayload>().Value = 99;
			Source.Instance.GetMutable<FJsonObjectConverterInstancedPayload>().Tag = TEXT("payload");

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterInstancedStructHolder::StaticStruct(), &Source, Json));

			FJsonObjectConverterInstancedStructHolder Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterInstancedStructHolder::StaticStruct(), &Target));

			if (!TestTrue("Target instance is valid", Target.Instance.IsValid()))
			{
				return;
			}
			TestTrue("Target script struct matches", Target.Instance.GetScriptStruct() == FJsonObjectConverterInstancedPayload::StaticStruct());
			const FJsonObjectConverterInstancedPayload& TargetPayload = Target.Instance.Get<FJsonObjectConverterInstancedPayload>();
			TestEqual("Value preserved", TargetPayload.Value, 99);
			TestEqual("Tag preserved", TargetPayload.Tag, FString(TEXT("payload")));
		});

		It("Import of another _structType replaces a held struct with that type, from its defaults", [this]()
		{
			FJsonObjectConverterInstancedStructHolder Target;
			Target.Instance.InitializeAs<FJsonObjectConverterInstancedPayload>();
			Target.Instance.GetMutable<FJsonObjectConverterInstancedPayload>().Value = 5;

			TSharedRef<FJsonObject> Instance = MakeShared<FJsonObject>();
			Instance->SetStringField(TEXT("_structType"), FJsonObjectConverterOtherInstancedPayload::StaticStruct()->GetPathName());
			Instance->SetStringField(TEXT("label"), TEXT("swapped"));
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("instance"), Instance);

			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterInstancedStructHolder::StaticStruct(), &Target));
			if (!TestTrue("Holds the named type", Target.Instance.GetScriptStruct() == FJsonObjectConverterOtherInstancedPayload::StaticStruct()))
			{
				return;
			}
			const FJsonObjectConverterOtherInstancedPayload& Swapped = Target.Instance.Get<FJsonObjectConverterOtherInstancedPayload>();
			TestEqual("Field from the JSON", Swapped.Label, FString(TEXT("swapped")));
			TestEqual("Field the JSON leaves out keeps the new type's default", Swapped.Count, 7);
		});

		It("Import naming the held _structType keeps the fields the JSON leaves out", [this]()
		{
			FJsonObjectConverterInstancedStructHolder Target;
			Target.Instance.InitializeAs<FJsonObjectConverterInstancedPayload>();
			Target.Instance.GetMutable<FJsonObjectConverterInstancedPayload>().Value = 5;

			TSharedRef<FJsonObject> Instance = MakeShared<FJsonObject>();
			Instance->SetStringField(TEXT("_structType"), FJsonObjectConverterInstancedPayload::StaticStruct()->GetPathName());
			Instance->SetStringField(TEXT("tag"), TEXT("kept"));
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("instance"), Instance);

			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterInstancedStructHolder::StaticStruct(), &Target));
			const FJsonObjectConverterInstancedPayload& Payload = Target.Instance.Get<FJsonObjectConverterInstancedPayload>();
			TestEqual("Field from the JSON", Payload.Tag, FString(TEXT("kept")));
			TestEqual("Field the JSON leaves out", Payload.Value, 5);
		});

		It("Import of a _structType outside a TInstancedStruct's base fails and leaves the held struct", [this]()
		{
			FJsonObjectConverterTypedInstancedStructHolder Target;
			Target.Typed.InitializeAs<FJsonObjectConverterInstancedDerived>();

			TSharedRef<FJsonObject> Typed = MakeShared<FJsonObject>();
			Typed->SetStringField(TEXT("_structType"), FJsonObjectConverterInstancedPayload::StaticStruct()->GetPathName());
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("typed"), Typed);

			AddExpectedError(TEXT("is not a"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			FText FailReason;
			TestFalse("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterTypedInstancedStructHolder::StaticStruct(), &Target,
				0, 0, false, &FailReason));
			TestTrue(FString::Printf(TEXT("Reason names the base: %s"), *FailReason.ToString()),
				FailReason.ToString().Contains(FJsonObjectConverterInstancedBase::StaticStruct()->GetAuthoredName()));
			TestTrue("Held struct unchanged", Target.Typed.GetScriptStruct() == FJsonObjectConverterInstancedDerived::StaticStruct());
		});

		It("Import of a _structType derived from a TInstancedStruct's base switches to it, in an array element too", [this]()
		{
			FJsonObjectConverterTypedInstancedStructHolder Target;
			Target.Typed.InitializeAs<FJsonObjectConverterInstancedBase>();

			TSharedRef<FJsonObject> Derived = MakeShared<FJsonObject>();
			Derived->SetStringField(TEXT("_structType"), FJsonObjectConverterInstancedDerived::StaticStruct()->GetPathName());
			Derived->SetStringField(TEXT("extra"), TEXT("more"));
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("typed"), Derived);
			Json->SetArrayField(TEXT("typedArray"), { MakeShared<FJsonValueObject>(Derived) });

			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterTypedInstancedStructHolder::StaticStruct(), &Target));
			TestTrue("Holds the derived type", Target.Typed.GetScriptStruct() == FJsonObjectConverterInstancedDerived::StaticStruct());
			TestEqual("Derived field", Target.Typed.Get<FJsonObjectConverterInstancedDerived>().Extra, FString(TEXT("more")));
			TestTrue("Element holds the derived type", Target.TypedArray.Num() == 1
				&& Target.TypedArray[0].GetScriptStruct() == FJsonObjectConverterInstancedDerived::StaticStruct());

			TSharedRef<FJsonObject> Outside = MakeShared<FJsonObject>();
			Outside->SetStringField(TEXT("_structType"), FJsonObjectConverterInstancedPayload::StaticStruct()->GetPathName());
			TSharedRef<FJsonObject> ElementJson = MakeShared<FJsonObject>();
			ElementJson->SetArrayField(TEXT("typedArray"), { MakeShared<FJsonValueObject>(Outside) });
			AddExpectedError(TEXT("is not a"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			TestFalse("An element outside the base fails", FJsonObjectConverter::JsonObjectToUStruct(ElementJson,
				FJsonObjectConverterTypedInstancedStructHolder::StaticStruct(), &Target));
		});
	});

	Describe("FInstancedPropertyBag", [this]()
	{
		// The converter has a special path for FInstancedPropertyBag that mirrors its FInstancedStruct
		// path but with two crucial differences pinned by these tests:
		//   1) Export emits a flat JSON object of the bag's properties — NO _structType discriminator,
		//      because the bag's UPropertyBag composition isn't designed to be reconstructed from JSON.
		//   2) Import requires the target bag to be PRE-INITIALIZED with a UPropertyBag. There is no
		//      discriminator to read, so an invalid bag has no schema for the converter to map JSON
		//      fields into and the per-property import returns false, unless the JSON object is empty
		//      as the invalid bag's own export is. Note that the converter does NOT
		//      check the bag's schema against the JSON: missing JSON fields leave bag values untouched
		//      and extra JSON fields are silently ignored, same as for any other UStruct import.

		It("Empty (invalid) bag exports as an empty JSON object", [this]()
		{
			FJsonObjectConverterPropertyBag Source;
			// Source.Bag left default-constructed -> IsValid() == false.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPropertyBag::StaticStruct(), &Source, Json));

			const TSharedPtr<FJsonObject>* BagObj = nullptr;
			if (!TestTrue("bag is a JSON object", Json->TryGetObjectField(TEXT("bag"), BagObj)))
			{
				return;
			}
			TestEqual("bag object is empty", (*BagObj)->Values.Num(), 0);
		});

		It("Export emits a flat object of the bag's properties with no _structType discriminator", [this]()
		{
			FJsonObjectConverterPropertyBag Source;
			Source.Bag.AddProperty(FName(TEXT("TestInt32")), EPropertyBagPropertyType::Int32);
			Source.Bag.AddProperty(FName(TEXT("TestString")), EPropertyBagPropertyType::String);
			Source.Bag.SetValueInt32(FName(TEXT("TestInt32")), 7);
			Source.Bag.SetValueString(FName(TEXT("TestString")), TEXT("hello"));

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPropertyBag::StaticStruct(), &Source, Json));

			const TSharedPtr<FJsonObject>* BagObj = nullptr;
			if (!TestTrue("bag is a JSON object", Json->TryGetObjectField(TEXT("bag"), BagObj)))
			{
				return;
			}
			// Unlike FInstancedStruct, the bag exports its UPropertyBag's properties directly with no
			// type discriminator — the receiver is expected to already know the schema.
			TestFalse("_structType is absent", (*BagObj)->HasField(TEXT("_structType")));

			int32 ExportedInt = 0;
			TestTrue("testInt32 emitted", (*BagObj)->TryGetNumberField(TEXT("testInt32"), ExportedInt));
			TestEqual("testInt32 value", ExportedInt, 7);

			FString ExportedString;
			TestTrue("testString emitted", (*BagObj)->TryGetStringField(TEXT("testString"), ExportedString));
			TestEqual("testString value", ExportedString, FString(TEXT("hello")));
		});

		It("Round-trip preserves primitive bag properties when target bag has matching schema", [this]()
		{
			FJsonObjectConverterPropertyBag Source;
			Source.Bag.AddProperties({
				{ FName(TEXT("TestBool")),   EPropertyBagPropertyType::Bool },
				{ FName(TEXT("TestInt32")),  EPropertyBagPropertyType::Int32 },
				{ FName(TEXT("TestFloat")),  EPropertyBagPropertyType::Float },
				{ FName(TEXT("TestDouble")), EPropertyBagPropertyType::Double },
				{ FName(TEXT("TestString")), EPropertyBagPropertyType::String },
				{ FName(TEXT("TestName")),   EPropertyBagPropertyType::Name },
			});
			Source.Bag.SetValueBool(FName(TEXT("TestBool")), true);
			Source.Bag.SetValueInt32(FName(TEXT("TestInt32")), -7);
			Source.Bag.SetValueFloat(FName(TEXT("TestFloat")), 1.5f);
			Source.Bag.SetValueDouble(FName(TEXT("TestDouble")), 2.71828);
			Source.Bag.SetValueString(FName(TEXT("TestString")), TEXT("hello"));
			Source.Bag.SetValueName(FName(TEXT("TestName")), FName(TEXT("SomeName")));

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPropertyBag::StaticStruct(), &Source, Json));

			// Target must be pre-initialized with the SAME schema; the converter has no way to recreate it from JSON.
			FJsonObjectConverterPropertyBag Target;
			Target.Bag.AddProperties({
				{ FName(TEXT("TestBool")),   EPropertyBagPropertyType::Bool },
				{ FName(TEXT("TestInt32")),  EPropertyBagPropertyType::Int32 },
				{ FName(TEXT("TestFloat")),  EPropertyBagPropertyType::Float },
				{ FName(TEXT("TestDouble")), EPropertyBagPropertyType::Double },
				{ FName(TEXT("TestString")), EPropertyBagPropertyType::String },
				{ FName(TEXT("TestName")),   EPropertyBagPropertyType::Name },
			});
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterPropertyBag::StaticStruct(), &Target));

			const TValueOrError<bool, EPropertyBagResult> BoolResult = Target.Bag.GetValueBool(FName(TEXT("TestBool")));
			if (TestTrue("Bool result valid", BoolResult.IsValid()))
			{
				TestTrue("Bool value", BoolResult.GetValue());
			}
			const TValueOrError<int32, EPropertyBagResult> Int32Result = Target.Bag.GetValueInt32(FName(TEXT("TestInt32")));
			if (TestTrue("Int32 result valid", Int32Result.IsValid()))
			{
				TestEqual("Int32 value", Int32Result.GetValue(), -7);
			}
			const TValueOrError<float, EPropertyBagResult> FloatResult = Target.Bag.GetValueFloat(FName(TEXT("TestFloat")));
			if (TestTrue("Float result valid", FloatResult.IsValid()))
			{
				TestEqual("Float value", FloatResult.GetValue(), 1.5f);
			}
			const TValueOrError<double, EPropertyBagResult> DoubleResult = Target.Bag.GetValueDouble(FName(TEXT("TestDouble")));
			if (TestTrue("Double result valid", DoubleResult.IsValid()))
			{
				TestEqual("Double value", DoubleResult.GetValue(), 2.71828);
			}
			const TValueOrError<FString, EPropertyBagResult> StringResult = Target.Bag.GetValueString(FName(TEXT("TestString")));
			if (TestTrue("String result valid", StringResult.IsValid()))
			{
				TestEqual("String value", StringResult.GetValue(), FString(TEXT("hello")));
			}
			const TValueOrError<FName, EPropertyBagResult> NameResult = Target.Bag.GetValueName(FName(TEXT("TestName")));
			if (TestTrue("Name result valid", NameResult.IsValid()))
			{
				TestEqual("Name value", NameResult.GetValue(), FName(TEXT("SomeName")));
			}
		});

		It("TArray<int32> bag property round-trips when target bag has matching schema", [this]()
		{
			const FName ArrayName(TEXT("TestIntArray"));

			FJsonObjectConverterPropertyBag Source;
			Source.Bag.AddContainerProperty(ArrayName, EPropertyBagContainerType::Array, EPropertyBagPropertyType::Int32);
			{
				TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> ArrayRef = Source.Bag.GetMutableArrayRef(ArrayName);
				if (!TestTrue("Source array ref valid", ArrayRef.IsValid()))
				{
					return;
				}
				FPropertyBagArrayRef& Array = ArrayRef.GetValue();
				Array.SetValueInt32(Array.AddValue(), 10);
				Array.SetValueInt32(Array.AddValue(), 20);
				Array.SetValueInt32(Array.AddValue(), 30);
			}

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterPropertyBag::StaticStruct(), &Source, Json));

			FJsonObjectConverterPropertyBag Target;
			Target.Bag.AddContainerProperty(ArrayName, EPropertyBagContainerType::Array, EPropertyBagPropertyType::Int32);
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterPropertyBag::StaticStruct(), &Target));

			TValueOrError<const FPropertyBagArrayRef, EPropertyBagResult> ArrayRef = Target.Bag.GetArrayRef(ArrayName);
			if (!TestTrue("Target array ref valid", ArrayRef.IsValid()))
			{
				return;
			}
			const FPropertyBagArrayRef& Array = ArrayRef.GetValue();
			if (!TestEqual("Array size", Array.Num(), 3))
			{
				return;
			}
			const TValueOrError<int32, EPropertyBagResult> E0 = Array.GetValueInt32(0);
			const TValueOrError<int32, EPropertyBagResult> E1 = Array.GetValueInt32(1);
			const TValueOrError<int32, EPropertyBagResult> E2 = Array.GetValueInt32(2);
			if (TestTrue("Element 0 valid", E0.IsValid())) { TestEqual("Element 0", E0.GetValue(), 10); }
			if (TestTrue("Element 1 valid", E1.IsValid())) { TestEqual("Element 1", E1.GetValue(), 20); }
			if (TestTrue("Element 2 valid", E2.IsValid())) { TestEqual("Element 2", E2.GetValue(), 30); }
		});

		It("Import fails when target bag is not pre-initialized with a schema", [this]()
		{
			// Build a JSON payload as if it came from a populated bag.
			TSharedRef<FJsonObject> BagObj = MakeShared<FJsonObject>();
			BagObj->SetNumberField(TEXT("testInt32"), 42);
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("bag"), BagObj);

			// Target's Bag is invalid (default-constructed), so the converter cannot resolve a
			// UPropertyBag schema and the import for this field fails. The converter logs an inner
			// "Unable to import JSON object" and outer "Unable to import JSON value" — match both with a
			// shared substring and allow any number of occurrences.
			AddExpectedError(TEXT("Unable to import JSON"), EAutomationExpectedErrorFlags::Contains, 0);

			FJsonObjectConverterPropertyBag Target;
			TestFalse("Import fails", FJsonObjectConverter::JsonObjectToUStruct(Root, FJsonObjectConverterPropertyBag::StaticStruct(), &Target));
			TestFalse("Target bag is still invalid", Target.Bag.IsValid());
		});

		It("Import of an empty object into a bag with no schema succeeds and leaves it empty", [this]()
		{
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("bag"), MakeShared<FJsonObject>());

			FJsonObjectConverterPropertyBag Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Root, FJsonObjectConverterPropertyBag::StaticStruct(), &Target));
			TestFalse("Target bag is still empty", Target.Bag.IsValid());
		});

		It("Missing JSON field for a bag property leaves the existing bag value untouched", [this]()
		{
			const FName IntName(TEXT("TestInt32"));
			const FName StringName(TEXT("TestString"));

			// JSON only supplies TestInt32. TestString is omitted.
			TSharedRef<FJsonObject> BagObj = MakeShared<FJsonObject>();
			BagObj->SetNumberField(TEXT("testInt32"), 123);
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("bag"), BagObj);

			FJsonObjectConverterPropertyBag Target;
			Target.Bag.AddProperty(IntName, EPropertyBagPropertyType::Int32);
			Target.Bag.AddProperty(StringName, EPropertyBagPropertyType::String);
			Target.Bag.SetValueString(StringName, TEXT("preserved"));

			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Root, FJsonObjectConverterPropertyBag::StaticStruct(), &Target));

			const TValueOrError<int32, EPropertyBagResult> Int32Result = Target.Bag.GetValueInt32(IntName);
			if (TestTrue("Int32 result valid", Int32Result.IsValid()))
			{
				TestEqual("Int32 was set from JSON", Int32Result.GetValue(), 123);
			}
			const TValueOrError<FString, EPropertyBagResult> StringResult = Target.Bag.GetValueString(StringName);
			if (TestTrue("String result valid", StringResult.IsValid()))
			{
				TestEqual("String left at original value", StringResult.GetValue(), FString(TEXT("preserved")));
			}
		});
	});

	Describe("Property flag filtering", [this]()
	{
		It("CheckFlags=CPF_Edit exports only EditAnywhere fields", [this]()
		{
			FJsonObjectConverterFiltered Source;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterFiltered::StaticStruct(), &Source, Json, CPF_Edit, 0));

			TestTrue("editableField present", Json->HasField(TEXT("editableField")));
			TestFalse("plainField absent (no CPF_Edit)", Json->HasField(TEXT("plainField")));
			TestFalse("transientField absent (no CPF_Edit)", Json->HasField(TEXT("transientField")));
		});

		It("SkipFlags=CPF_Transient omits transient fields and keeps the rest", [this]()
		{
			FJsonObjectConverterFiltered Source;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterFiltered::StaticStruct(), &Source, Json, 0, CPF_Transient));

			TestTrue("editableField present", Json->HasField(TEXT("editableField")));
			TestTrue("plainField present", Json->HasField(TEXT("plainField")));
			TestFalse("transientField omitted", Json->HasField(TEXT("transientField")));
		});

		It("Default flags implicitly skip transient and deprecated properties", [this]()
		{
			// UStructToJsonAttributes ORs CPF_Deprecated | CPF_Transient into SkipFlags before
			// iterating, regardless of what the caller passed. So even with (0, 0) the converter
			// will refuse to emit transient/deprecated fields. This pins that contract.
			FJsonObjectConverterFiltered Source;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterFiltered::StaticStruct(), &Source, Json));

			TestTrue("editableField present", Json->HasField(TEXT("editableField")));
			TestTrue("plainField present", Json->HasField(TEXT("plainField")));
			TestFalse("transientField is implicitly omitted", Json->HasField(TEXT("transientField")));
		});
	});

	Describe("Missing fields and null subobjects", [this]()
	{
		It("Missing JSON field leaves the destination property untouched", [this]()
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("testInt32"), 123);
			// testBool and testString deliberately omitted.

			FJsonObjectConverterPrimitives Target;
			Target.TestBool = true;
			Target.TestString = TEXT("preserved");
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target));

			TestEqual("Int32 was set from JSON", Target.TestInt32, 123);
			TestTrue("Bool left at original value", Target.TestBool);
			TestEqual("String left at original value", Target.TestString, FString(TEXT("preserved")));
		});

		It("Null instanced UObject* exports as the string \"None\"", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();
			// Top->TestInstancedObject is null by default.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Top.Get(), Json));

			FString StringValue;
			if (!TestTrue("testInstancedObject is a JSON string", Json->TryGetStringField(TEXT("testInstancedObject"), StringValue)))
			{
				return;
			}
			TestEqual("Value is None", StringValue, FString(TEXT("None")));
		});
	});
	
	Describe("Direct UPROPERTY(Instanced) UObject* on a UObject", [this]()
	{
		It("Export emits a nested JSON object with _ClassName", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();
			Top->TestInstancedObject = NewObject<UJsonObjectConverterTestObject>(Top.Get());

			TSharedRef<FJsonObject> OutJson = MakeShared<FJsonObject>();
			TestTrue("Export succeeds", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Top.Get(), OutJson));

			const TSharedPtr<FJsonObject>* SubObj = nullptr;
			if (!TestTrue("testInstancedObject is a JSON object", OutJson->TryGetObjectField(TEXT("testInstancedObject"), SubObj)))
			{
				return;
			}
			FString ClassName;
			TestTrue("Has _ClassName", (*SubObj)->TryGetStringField(TEXT("_ClassName"), ClassName));
			TestEqual("_ClassName matches", ClassName, UJsonObjectConverterTestObject::StaticClass()->GetPathName());
		});

		It("Import allocates the subobject with the top UObject as Outer", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();

			TSharedRef<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("_ClassName"), UJsonObjectConverterTestObject::StaticClass()->GetPathName());
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("testInstancedObject"), Inner);

			TestTrue("Import succeeds", FJsonObjectConverter::JsonObjectToUStruct(Root, UJsonObjectConverterTestObject::StaticClass(), Top.Get()));

			UJsonObjectConverterTestObject* Created = Top->TestInstancedObject.Get();
			if (!TestNotNull("Subobject created", Created))
			{
				return;
			}
			TestTrue("Outer is the top UObject", Created->GetOuter() == Top.Get());
			TestTrue("Outer is NOT the transient package", Created->GetOuter() != GetTransientPackage());
		});

		It("Round-trip preserves the subobject and its Outer", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Source = NewObject<UJsonObjectConverterTestObject>();
			Source->TestInstancedObject = NewObject<UJsonObjectConverterTestObject>(Source.Get());

			TSharedRef<FJsonObject> JsonObj = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Source.Get(), JsonObj));

			TObjectPtr<UJsonObjectConverterTestObject> Target = NewObject<UJsonObjectConverterTestObject>();
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(JsonObj, UJsonObjectConverterTestObject::StaticClass(), Target.Get()));

			UJsonObjectConverterTestObject* Created = Target->TestInstancedObject.Get();
			if (!TestNotNull("Sub created on target", Created))
			{
				return;
			}
			TestTrue("Outer is the target UObject", Created->GetOuter() == Target.Get());
		});
	});

	Describe("Direct UPROPERTY(Instanced) TArray<UObject*> on a UObject", [this]()
	{
		It("Export emits a JSON array of nested objects with _ClassName", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();
			Top->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Top.Get()));
			Top->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Top.Get()));

			TSharedRef<FJsonObject> OutJson = MakeShared<FJsonObject>();
			TestTrue("Export succeeds", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Top.Get(), OutJson));

			const TArray<TSharedPtr<FJsonValue>>* ArrPtr = nullptr;
			if (!TestTrue("testInstancedArray is a JSON array", OutJson->TryGetArrayField(TEXT("testInstancedArray"), ArrPtr)))
			{
				return;
			}
			if (!TestEqual("Array has two elements", ArrPtr->Num(), 2))
			{
				return;
			}
			for (const TSharedPtr<FJsonValue>& Elem : *ArrPtr)
			{
				if (!TestEqual("Element is an object", Elem->Type, EJson::Object))
				{
					continue;
				}
				FString ClassName;
				TestTrue("Element has _ClassName", Elem->AsObject()->TryGetStringField(TEXT("_ClassName"), ClassName));
			}
		});

		It("Import allocates array elements with the top UObject as Outer", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();

			TArray<TSharedPtr<FJsonValue>> JsonArray;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				TSharedRef<FJsonObject> Elem = MakeShared<FJsonObject>();
				Elem->SetStringField(TEXT("_ClassName"), UJsonObjectConverterTestObject::StaticClass()->GetPathName());
				JsonArray.Add(MakeShared<FJsonValueObject>(Elem));
			}
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("testInstancedArray"), JsonArray);

			TestTrue("Import succeeds", FJsonObjectConverter::JsonObjectToUStruct(Root, UJsonObjectConverterTestObject::StaticClass(), Top.Get()));

			if (!TestEqual("Array size", Top->TestInstancedArray.Num(), 2))
			{
				return;
			}
			for (int32 Index = 0; Index < Top->TestInstancedArray.Num(); ++Index)
			{
				UJsonObjectConverterTestObject* Elem = Top->TestInstancedArray[Index].Get();
				if (!TestNotNull(*FString::Printf(TEXT("Element %d created"), Index), Elem))
				{
					continue;
				}
				TestTrue(*FString::Printf(TEXT("Element %d Outer is top"), Index), Elem->GetOuter() == Top.Get());
			}
		});

		It("Round-trip preserves array contents and Outers", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Source = NewObject<UJsonObjectConverterTestObject>();
			Source->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Source.Get()));

			TSharedRef<FJsonObject> JsonObj = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Source.Get(), JsonObj));

			TObjectPtr<UJsonObjectConverterTestObject> Target = NewObject<UJsonObjectConverterTestObject>();
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(JsonObj, UJsonObjectConverterTestObject::StaticClass(), Target.Get()));

			if (!TestEqual("Array size", Target->TestInstancedArray.Num(), 1))
			{
				return;
			}
			UJsonObjectConverterTestObject* Elem = Target->TestInstancedArray[0].Get();
			if (!TestNotNull("Element created", Elem))
			{
				return;
			}
			TestTrue("Element Outer is target", Elem->GetOuter() == Target.Get());
		});
	});

	Describe("UPROPERTY(Instanced) TArray<UObject*> nested inside a USTRUCT member", [this]()
	{
		// FJsonObjectConverterInstancedArrayContainer is a USTRUCT whose only field is
		//   UPROPERTY(Instanced) TArray<TObjectPtr<UJsonObjectConverterTestObject>> TestInstancedArray;
		// UJsonObjectConverterTestObject has it as a UPROPERTY() member named TestInstancedObjectContainer.
		// This is the case where the import has to keep the top UObject as the outer across a
		// FStructProperty recursion when allocating the instanced array elements inside the struct.

		It("Export emits a nested JSON object holding the array of subobjects", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();
			Top->TestInstancedObjectContainer.TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Top.Get()));

			TSharedRef<FJsonObject> OutJson = MakeShared<FJsonObject>();
			TestTrue("Export succeeds", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Top.Get(), OutJson));

			const TSharedPtr<FJsonObject>* WrapperObj = nullptr;
			if (!TestTrue("testInstancedObjectContainer is a JSON object", OutJson->TryGetObjectField(TEXT("testInstancedObjectContainer"), WrapperObj)))
			{
				return;
			}
			const TArray<TSharedPtr<FJsonValue>>* ArrPtr = nullptr;
			if (!TestTrue("Nested testInstancedArray is a JSON array", (*WrapperObj)->TryGetArrayField(TEXT("testInstancedArray"), ArrPtr)))
			{
				return;
			}
			if (!TestEqual("Array has one element", ArrPtr->Num(), 1))
			{
				return;
			}
			TestEqual("Element is an object", (*ArrPtr)[0]->Type, EJson::Object);
		});

		It("Import allocates nested array elements with the top UObject as Outer", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Top = NewObject<UJsonObjectConverterTestObject>();

			TSharedRef<FJsonObject> Elem = MakeShared<FJsonObject>();
			Elem->SetStringField(TEXT("_ClassName"), UJsonObjectConverterTestObject::StaticClass()->GetPathName());
			TArray<TSharedPtr<FJsonValue>> JsonArray;
			JsonArray.Add(MakeShared<FJsonValueObject>(Elem));

			TSharedRef<FJsonObject> Wrapper = MakeShared<FJsonObject>();
			Wrapper->SetArrayField(TEXT("testInstancedArray"), JsonArray);
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("testInstancedObjectContainer"), Wrapper);

			TestTrue("Import succeeds", FJsonObjectConverter::JsonObjectToUStruct(Root, UJsonObjectConverterTestObject::StaticClass(), Top.Get()));

			if (!TestEqual("Nested array size", Top->TestInstancedObjectContainer.TestInstancedArray.Num(), 1))
			{
				return;
			}
			UJsonObjectConverterTestObject* Created = Top->TestInstancedObjectContainer.TestInstancedArray[0].Get();
			if (!TestNotNull("Element created", Created))
			{
				return;
			}
			TestTrue("Outer is the top UObject", Created->GetOuter() == Top.Get());
			TestTrue("Outer is NOT the transient package", Created->GetOuter() != GetTransientPackage());
		});

		It("Round-trip preserves nested array contents and Outers", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Source = NewObject<UJsonObjectConverterTestObject>();
			Source->TestInstancedObjectContainer.TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Source.Get()));

			TSharedRef<FJsonObject> JsonObj = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Source.Get(), JsonObj));

			TObjectPtr<UJsonObjectConverterTestObject> Target = NewObject<UJsonObjectConverterTestObject>();
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(JsonObj, UJsonObjectConverterTestObject::StaticClass(), Target.Get()));

			if (!TestEqual("Nested array size", Target->TestInstancedObjectContainer.TestInstancedArray.Num(), 1))
			{
				return;
			}
			UJsonObjectConverterTestObject* Elem = Target->TestInstancedObjectContainer.TestInstancedArray[0].Get();
			if (!TestNotNull("Element created", Elem))
			{
				return;
			}
			TestTrue("Element Outer is target", Elem->GetOuter() == Target.Get());
		});
	});

	Describe("End-to-end round-trip: fully-populated A -> blank B should mirror A", [this]()
	{
		It("All instanced fields are reconstructed on B with correct classes, outers, and counts", [this]()
		{
			// Set up Source (A) with every UPROPERTY populated:
			//   - TestInstancedObject       : a direct instanced subobject
			//   - TestInstancedArray        : two direct instanced elements
			//   - TestInstancedObjectContainer.TestInstancedArray : one struct-nested instanced element
			TObjectPtr<UJsonObjectConverterTestObject> Source = NewObject<UJsonObjectConverterTestObject>();
			Source->TestInstancedObject = NewObject<UJsonObjectConverterTestObject>(Source.Get());
			Source->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Source.Get()));
			Source->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Source.Get()));
			Source->TestInstancedObjectContainer.TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(Source.Get()));

			// Export A to JSON.
			TSharedRef<FJsonObject> JsonObj = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Source.Get(), JsonObj));

			// Import into a blank Target (B).
			TObjectPtr<UJsonObjectConverterTestObject> Target = NewObject<UJsonObjectConverterTestObject>();
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(JsonObj, UJsonObjectConverterTestObject::StaticClass(), Target.Get()));

			// 1) Direct instanced UObject*.
			UJsonObjectConverterTestObject* TargetSub = Target->TestInstancedObject.Get();
			if (!TestNotNull("Target->TestInstancedObject reconstructed", TargetSub))
			{
				return;
			}
			TestEqual("Sub class matches Source's sub", TargetSub->GetClass(), Source->TestInstancedObject->GetClass());
			TestTrue("Sub Outer is Target (mirrors Source.sub.Outer == Source)", TargetSub->GetOuter() == Target.Get());

			// 2) Direct instanced TArray.
			if (!TestEqual("Direct array element count matches Source", Target->TestInstancedArray.Num(), Source->TestInstancedArray.Num()))
			{
				return;
			}
			for (int32 Index = 0; Index < Target->TestInstancedArray.Num(); ++Index)
			{
				UJsonObjectConverterTestObject* TargetElem = Target->TestInstancedArray[Index].Get();
				UJsonObjectConverterTestObject* SourceElem = Source->TestInstancedArray[Index].Get();
				if (!TestNotNull(*FString::Printf(TEXT("Target direct array[%d] reconstructed"), Index), TargetElem))
				{
					continue;
				}
				TestEqual(*FString::Printf(TEXT("Direct array[%d] class matches"), Index), TargetElem->GetClass(), SourceElem->GetClass());
				TestTrue(*FString::Printf(TEXT("Direct array[%d] Outer is Target"), Index), TargetElem->GetOuter() == Target.Get());
			}

			// 3) Struct-nested instanced TArray.
			const TArray<TObjectPtr<UJsonObjectConverterTestObject>>& TargetNested = Target->TestInstancedObjectContainer.TestInstancedArray;
			const TArray<TObjectPtr<UJsonObjectConverterTestObject>>& SourceNested = Source->TestInstancedObjectContainer.TestInstancedArray;
			if (!TestEqual("Struct-nested array element count matches Source", TargetNested.Num(), SourceNested.Num()))
			{
				return;
			}
			for (int32 Index = 0; Index < TargetNested.Num(); ++Index)
			{
				UJsonObjectConverterTestObject* TargetElem = TargetNested[Index].Get();
				UJsonObjectConverterTestObject* SourceElem = SourceNested[Index].Get();
				if (!TestNotNull(*FString::Printf(TEXT("Target struct-nested array[%d] reconstructed"), Index), TargetElem))
				{
					continue;
				}
				TestEqual(*FString::Printf(TEXT("Struct-nested array[%d] class matches"), Index), TargetElem->GetClass(), SourceElem->GetClass());
				TestTrue(*FString::Printf(TEXT("Struct-nested array[%d] Outer is Target"), Index), TargetElem->GetOuter() == Target.Get());
			}

			// 4) Pointer identity is NOT preserved (Target owns fresh instances).
			TestTrue("Sub is a fresh instance, not Source's", TargetSub != Source->TestInstancedObject.Get());
		});
	});

	Describe("Recursive: a subobject that itself owns instanced subobjects", [this]()
	{
		It("Round-trip preserves the two-level Outer chain", [this]()
		{
			// Source owns Sub via TestInstancedObject; Sub owns Leaf via TestInstancedArray[0].
			// After round-trip, the recreated leaf's Outer should be the recreated sub, not the
			// new top — i.e. when the converter descends into the freshly-allocated sub it must
			// use that sub as the owner for its own instanced fields.
			TObjectPtr<UJsonObjectConverterTestObject> Source = NewObject<UJsonObjectConverterTestObject>();
			TObjectPtr<UJsonObjectConverterTestObject> SourceSub = NewObject<UJsonObjectConverterTestObject>(Source.Get());
			Source->TestInstancedObject = SourceSub;
			SourceSub->TestInstancedArray.Add(NewObject<UJsonObjectConverterTestObject>(SourceSub.Get()));

			TSharedRef<FJsonObject> JsonObj = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(UJsonObjectConverterTestObject::StaticClass(), Source.Get(), JsonObj));

			TObjectPtr<UJsonObjectConverterTestObject> Target = NewObject<UJsonObjectConverterTestObject>();
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(JsonObj, UJsonObjectConverterTestObject::StaticClass(), Target.Get()));

			UJsonObjectConverterTestObject* TargetSub = Target->TestInstancedObject.Get();
			if (!TestNotNull("Sub created", TargetSub))
			{
				return;
			}
			TestTrue("Sub Outer is target", TargetSub->GetOuter() == Target.Get());

			if (!TestEqual("Sub array size", TargetSub->TestInstancedArray.Num(), 1))
			{
				return;
			}
			UJsonObjectConverterTestObject* Leaf = TargetSub->TestInstancedArray[0].Get();
			if (!TestNotNull("Leaf created", Leaf))
			{
				return;
			}
			TestTrue("Leaf Outer is sub (not target, not transient)", Leaf->GetOuter() == TargetSub);
		});
	});

	Describe("Reference / pointer property variants", [this]()
	{
		// The raw converter exports every reference-like property as a path string
		// (via the property's ExportTextItem_Direct) and imports it back by resolving
		// the string. The toolset registry's reference converter rewrites all of these
		// into a uniform `{ "refPath": "..." }` JSON object — these tests show what the
		// engine path produces and round-trips without that layer.

		It("Hard TObjectPtr exports as the object's path string and round-trips to the same instance", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Referent = NewObject<UJsonObjectConverterTestObject>();

			FJsonObjectConverterReferences Source;
			Source.TestObject = Referent;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testObject is a JSON string", Json->TryGetStringField(TEXT("testObject"), Path)))
			{
				return;
			}
			// ExportTextItem_Direct on an object property emits "<ClassPath>'<ObjectPath>'" — UE's
			// full textual object form. The referent's GetPathName is the inner ObjectPath piece
			// of that, not the whole thing, so use Contains rather than equality.
			TestTrue("Exported path contains the referent's GetPathName", Path.Contains(Referent->GetPathName(), ESearchCase::CaseSensitive));

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestTrue("Target resolves to the same instance", Target.TestObject == Referent);
		});

		It("Null TObjectPtr exports as the string \"None\" and imports back to null", [this]()
		{
			FJsonObjectConverterReferences Source;
			// TestObject left null.

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			TestTrue("testObject is a JSON string", Json->TryGetStringField(TEXT("testObject"), Path));
			TestEqual("Value is None", Path, FString(TEXT("None")));

			FJsonObjectConverterReferences Target;
			Target.TestObject = NewObject<UJsonObjectConverterTestObject>(); // pre-populate to detect reset
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestTrue("Target reset to null", Target.TestObject == nullptr);
		});

		It("TSoftObjectPtr round-trips its path", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Referent = NewObject<UJsonObjectConverterTestObject>();

			FJsonObjectConverterReferences Source;
			Source.TestSoftObject = Referent;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testSoftObject is a JSON string", Json->TryGetStringField(TEXT("testSoftObject"), Path)))
			{
				return;
			}
			TestEqual("Soft path matches referent path", Path, Referent->GetPathName());

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestEqual("Target soft path matches source", Target.TestSoftObject.ToString(), Source.TestSoftObject.ToString());
		});

		It("TWeakObjectPtr round-trips to the same live instance", [this]()
		{
			TObjectPtr<UJsonObjectConverterTestObject> Referent = NewObject<UJsonObjectConverterTestObject>();

			FJsonObjectConverterReferences Source;
			Source.TestWeakObject = Referent;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestTrue("Target weak resolves to the same instance", Target.TestWeakObject.Get() == Referent.Get());
		});

		It("TSubclassOf round-trips its class", [this]()
		{
			FJsonObjectConverterReferences Source;
			Source.TestSubclass = UJsonObjectConverterTestObject::StaticClass();

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testSubclass is a JSON string", Json->TryGetStringField(TEXT("testSubclass"), Path)))
			{
				return;
			}
			// A class property's text export wraps the class path: "/Script/CoreUObject.Class'<ClassPath>'".
			// The referenced StaticClass path is embedded — assert containment, not equality.
			const FString ExpectedClassPath = UJsonObjectConverterTestObject::StaticClass()->GetPathName();
			TestTrue("Exported path contains the referenced class path", Path.Contains(ExpectedClassPath, ESearchCase::CaseSensitive));

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestTrue("Target subclass matches", Target.TestSubclass == UJsonObjectConverterTestObject::StaticClass());
		});

		It("TSoftClassPtr round-trips its class path", [this]()
		{
			FJsonObjectConverterReferences Source;
			Source.TestSoftClass = UJsonObjectConverterTestObject::StaticClass();

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testSoftClass is a JSON string", Json->TryGetStringField(TEXT("testSoftClass"), Path)))
			{
				return;
			}
			TestEqual("Soft class path matches StaticClass path", Path, UJsonObjectConverterTestObject::StaticClass()->GetPathName());

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestEqual("Target soft class path matches source", Target.TestSoftClass.ToString(), Source.TestSoftClass.ToString());
		});

		It("FSoftObjectPath round-trips its path string", [this]()
		{
			const FString ExpectedPath = TEXT("/Game/Fake/Path.Path");

			FJsonObjectConverterReferences Source;
			Source.TestSoftObjectPath = FSoftObjectPath(ExpectedPath);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testSoftObjectPath is a JSON string", Json->TryGetStringField(TEXT("testSoftObjectPath"), Path)))
			{
				return;
			}
			TestEqual("Exported path matches source", Path, ExpectedPath);

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestEqual("Target path matches source", Target.TestSoftObjectPath.ToString(), ExpectedPath);
		});

		It("FSoftClassPath round-trips its class path string", [this]()
		{
			const FString ExpectedPath = UJsonObjectConverterTestObject::StaticClass()->GetPathName();

			FJsonObjectConverterReferences Source;
			Source.TestSoftClassPath = FSoftClassPath(ExpectedPath);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterReferences::StaticStruct(), &Source, Json));

			FString Path;
			if (!TestTrue("testSoftClassPath is a JSON string", Json->TryGetStringField(TEXT("testSoftClassPath"), Path)))
			{
				return;
			}
			TestEqual("Exported path matches source", Path, ExpectedPath);

			FJsonObjectConverterReferences Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterReferences::StaticStruct(), &Target));
			TestEqual("Target class path matches source", Target.TestSoftClassPath.ToString(), ExpectedPath);
		});
	});

	Describe("Import diagnostics (OutDiagnostics)", [this]()
	{
		// FJsonObjectConverter can collect structured diagnostics into an optional out-array without
		// changing what it imports: unmatched JSON keys and scalar type mismatches are reported while
		// the destination is still written exactly as before. A null sink (the default) is covered by
		// every other test in this spec.
		It("Collects no diagnostics for a fully-valid import", [this]()
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("testInt32"), 7);

			FJsonObjectConverterPrimitives Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics));

			TestEqual("No diagnostics", Diagnostics.Num(), 0);
			TestEqual("Value applied", Target.TestInt32, 7);
		});

		It("Emits an UnmatchedKey diagnostic for a JSON key with no FProperty", [this]()
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("testInt32"), 7);
			Json->SetStringField(TEXT("bogusKey"), TEXT("x"));

			FJsonObjectConverterPrimitives Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics);

			int32 UnmatchedCount = 0;
			FString FoundKey;
			for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
			{
				if (Diagnostic.Kind == EJsonImportDiagnosticKind::UnmatchedKey)
				{
					++UnmatchedCount;
					FoundKey = Diagnostic.JsonKey;
				}
			}
			TestEqual("One unmatched key", UnmatchedCount, 1);
			TestEqual("The unmatched key", FoundKey, FString(TEXT("bogusKey")));
			TestEqual("Matched value still applied", Target.TestInt32, 7);
		});

		It("Skips reserved underscore keys when collecting unmatched keys", [this]()
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("testInt32"), 7);
			Json->SetStringField(TEXT("_structType"), TEXT("/Script/Whatever"));

			FJsonObjectConverterPrimitives Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics);

			TestEqual("Reserved key produces no diagnostic", Diagnostics.Num(), 0);
		});

		It("Emits a TypeMismatch diagnostic when a scalar is given the wrong JSON type", [this]()
		{
			// A bool given an object: AsBool() logs and returns the default (unchanged behavior); the
			// new diagnostic is layered on top.
			AddExpectedError(TEXT("used as a"), EAutomationExpectedErrorFlags::Contains, 0);

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("testBool"), MakeShared<FJsonObject>());

			FJsonObjectConverterPrimitives Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics);

			int32 TypeMismatchCount = 0;
			for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
			{
				if (Diagnostic.Kind == EJsonImportDiagnosticKind::TypeMismatch)
				{
					++TypeMismatchCount;
				}
			}
			TestEqual("One type mismatch", TypeMismatchCount, 1);
		});

		It("Does not flag an accepted coercion (numeric string to int)", [this]()
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("testInt32"), TEXT("42"));

			FJsonObjectConverterPrimitives Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterPrimitives::StaticStruct(), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics);

			TestEqual("No diagnostics", Diagnostics.Num(), 0);
			TestEqual("String parsed to int", Target.TestInt32, 42);
		});
	});

	Describe("String import into integer and bool properties", [this]()
	{
		// Imports {"<Field>": "<Text>"} into Target. Returns the converter's result and reports how many
		// TypeMismatch diagnostics it collected and the fail reason it set.
		auto ImportString = [](const TCHAR* Field, const TCHAR* Text, FJsonObjectConverterStrictScalars& Target, int32& OutMismatches, FText& OutFailReason)
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(Field, Text);
			TArray<FJsonImportDiagnostic> Diagnostics;
			const bool bImported = FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterStrictScalars::StaticStruct(), &Target, 0, 0, false, &OutFailReason, nullptr, &Diagnostics);
			OutMismatches = 0;
			for (const FJsonImportDiagnostic& Diagnostic : Diagnostics)
			{
				if (Diagnostic.Kind == EJsonImportDiagnosticKind::TypeMismatch)
				{
					++OutMismatches;
				}
			}
			return bImported;
		};

		// Every rejection logs from the scalar branch and again from the struct loop.
		auto ExpectRejectionLogs = [this]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
		};

		It("Accepts a decimal string with an optional sign and surrounding whitespace", [this, ImportString]()
		{
			FJsonObjectConverterStrictScalars Target;
			int32 Mismatches = 0;
			FText FailReason;
			TestTrue("\"42\"", ImportString(TEXT("testInt32"), TEXT("42"), Target, Mismatches, FailReason));
			TestEqual("\"42\" value", Target.TestInt32, 42);
			TestTrue("\" 5 \"", ImportString(TEXT("testInt32"), TEXT(" 5 "), Target, Mismatches, FailReason));
			TestEqual("\" 5 \" value", Target.TestInt32, 5);
			TestTrue("\"+7\"", ImportString(TEXT("testInt32"), TEXT("+7"), Target, Mismatches, FailReason));
			TestEqual("\"+7\" value", Target.TestInt32, 7);
			TestTrue("\"-7\"", ImportString(TEXT("testInt32"), TEXT("-7"), Target, Mismatches, FailReason));
			TestEqual("\"-7\" value", Target.TestInt32, -7);
			TestTrue("\"010\" is decimal", ImportString(TEXT("testInt32"), TEXT("010"), Target, Mismatches, FailReason));
			TestEqual("\"010\" value", Target.TestInt32, 10);
			TestEqual("No mismatch", Mismatches, 0);
		});

		It("Accepts the full unsigned range for a uint64 and the full signed range for an int64", [this, ImportString]()
		{
			FJsonObjectConverterStrictScalars Target;
			int32 Mismatches = 0;
			FText FailReason;
			TestTrue("Above INT64_MAX into uint64", ImportString(TEXT("testUInt64"), TEXT("18446744073709551615"), Target, Mismatches, FailReason));
			TestTrue("uint64 value", Target.TestUInt64 == MAX_uint64);
			TestTrue("INT64_MIN into int64", ImportString(TEXT("testInt64"), TEXT("-9223372036854775808"), Target, Mismatches, FailReason));
			TestTrue("int64 value", Target.TestInt64 == MIN_int64);
			TestEqual("No mismatch", Mismatches, 0);
		});

		It("Rejects text that is not a whole decimal number and leaves the property untouched", [this, ImportString, ExpectRejectionLogs]()
		{
			ExpectRejectionLogs();
			const TCHAR* Rejected[] = { TEXT("lots"), TEXT(""), TEXT(" "), TEXT("-"), TEXT("+"), TEXT("0x10"), TEXT("1.5"), TEXT("5 apples"), TEXT("Alpha") };
			for (const TCHAR* Text : Rejected)
			{
				FJsonObjectConverterStrictScalars Target;
				Target.TestInt32 = 99;
				int32 Mismatches = 0;
				FText FailReason;
				TestFalse(FString::Printf(TEXT("\"%s\" rejected"), Text), ImportString(TEXT("testInt32"), Text, Target, Mismatches, FailReason));
				TestEqual(FString::Printf(TEXT("\"%s\" leaves the value"), Text), Target.TestInt32, 99);
				TestEqual(FString::Printf(TEXT("\"%s\" one mismatch"), Text), Mismatches, 1);
				TestFalse(FString::Printf(TEXT("\"%s\" fail reason set"), Text), FailReason.IsEmpty());
			}
		});

		It("Rejects a number the property cannot hold", [this, ImportString, ExpectRejectionLogs]()
		{
			ExpectRejectionLogs();
			FJsonObjectConverterStrictScalars Target;
			Target.TestUInt8 = 9;
			Target.TestInt8 = 9;
			Target.TestUInt64 = 9;
			Target.TestInt64 = 9;
			int32 Mismatches = 0;
			FText FailReason;
			TestFalse("\"300\" into uint8", ImportString(TEXT("testUInt8"), TEXT("300"), Target, Mismatches, FailReason));
			TestEqual("uint8 untouched", (int32)Target.TestUInt8, 9);
			TestFalse("\"-1\" into uint8", ImportString(TEXT("testUInt8"), TEXT("-1"), Target, Mismatches, FailReason));
			TestEqual("uint8 untouched by -1", (int32)Target.TestUInt8, 9);
			TestFalse("\"128\" into int8", ImportString(TEXT("testInt8"), TEXT("128"), Target, Mismatches, FailReason));
			TestEqual("int8 untouched", (int32)Target.TestInt8, 9);
			TestFalse("\"-1\" into uint64", ImportString(TEXT("testUInt64"), TEXT("-1"), Target, Mismatches, FailReason));
			TestTrue("uint64 untouched", Target.TestUInt64 == 9);
			TestFalse("Above UINT64_MAX into uint64", ImportString(TEXT("testUInt64"), TEXT("99999999999999999999"), Target, Mismatches, FailReason));
			TestTrue("uint64 untouched by overflow", Target.TestUInt64 == 9);
			TestFalse("Above INT64_MAX into int64", ImportString(TEXT("testInt64"), TEXT("9223372036854775808"), Target, Mismatches, FailReason));
			TestTrue("int64 untouched", Target.TestInt64 == 9);
			TestEqual("Last rejection reported one mismatch", Mismatches, 1);
		});

		It("Accepts the bool words and integers FString::ToBool recognizes, case-insensitive", [this, ImportString]()
		{
			// Same answers ToBool gives for these: the word spellings, and anything its Atoi reads as non-zero,
			// which is why "1.5" counts as true here while the integer branch refuses it.
			FJsonObjectConverterStrictScalars Target;
			int32 Mismatches = 0;
			FText FailReason;
			const TCHAR* TrueSpellings[] = { TEXT("true"), TEXT("TRUE"), TEXT("Yes"), TEXT("on"), TEXT("1"), TEXT("2"), TEXT("-1"), TEXT("1.5"), TEXT(" true ") };
			for (const TCHAR* Text : TrueSpellings)
			{
				Target.TestBool = false;
				TestTrue(FString::Printf(TEXT("\"%s\" accepted"), Text), ImportString(TEXT("testBool"), Text, Target, Mismatches, FailReason));
				TestTrue(FString::Printf(TEXT("\"%s\" is true"), Text), Target.TestBool);
			}
			const TCHAR* FalseSpellings[] = { TEXT("false"), TEXT("False"), TEXT("no"), TEXT("OFF"), TEXT("0"), TEXT(" 0 ") };
			for (const TCHAR* Text : FalseSpellings)
			{
				Target.TestBool = true;
				TestTrue(FString::Printf(TEXT("\"%s\" accepted"), Text), ImportString(TEXT("testBool"), Text, Target, Mismatches, FailReason));
				TestFalse(FString::Printf(TEXT("\"%s\" is false"), Text), Target.TestBool);
			}
			TestEqual("No mismatch", Mismatches, 0);
		});

		It("Rejects bool text ToBool could not parse and leaves the property untouched", [this, ImportString, ExpectRejectionLogs]()
		{
			// ToBool answered false to all of these; they are the bool counterpart of "lots" into an int. Only a
			// plain "0" is kept as a false integer, so "000" and "-0" fall in here too.
			ExpectRejectionLogs();
			const TCHAR* Rejected[] = { TEXT("maybe"), TEXT("true x"), TEXT(""), TEXT("0.5"), TEXT("000"), TEXT("-0"), TEXT("yes please") };
			for (const TCHAR* Text : Rejected)
			{
				FJsonObjectConverterStrictScalars Target;
				Target.TestBool = true;
				int32 Mismatches = 0;
				FText FailReason;
				TestFalse(FString::Printf(TEXT("\"%s\" rejected"), Text), ImportString(TEXT("testBool"), Text, Target, Mismatches, FailReason));
				TestTrue(FString::Printf(TEXT("\"%s\" leaves the value"), Text), Target.TestBool);
				TestEqual(FString::Printf(TEXT("\"%s\" one mismatch"), Text), Mismatches, 1);
				TestFalse(FString::Printf(TEXT("\"%s\" fail reason set"), Text), FailReason.IsEmpty());
			}
		});
	});

	//
	// EJsonObjectConversionFlags::OmitStructMemberDefaults
	//
	// Omitting a member must be equivalent to the schema's "default" for it, so these tests also
	// check the data against what JsonSchemaGenerator advertises.
	//
	Describe("OmitStructMemberDefaults", [this]()
	{
		It("Without the flag every member is exported", [this]()
		{
			const FJsonObjectConverterDefaultsOuter Source;

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterDefaultsOuter::StaticStruct(), &Source, Json));

			TestTrue("testCount present", Json->HasField(TEXT("testCount")));
			TestTrue("testLabel present", Json->HasField(TEXT("testLabel")));
			TestTrue("testInner present", Json->HasField(TEXT("testInner")));
			TestTrue("testInnerArray present", Json->HasField(TEXT("testInnerArray")));
		});

		It("A default-constructed struct exports as an empty object", [this]()
		{
			TestEqual("No members", ExportOmittingDefaults(*this, FJsonObjectConverterDefaultsOuter())->Values.Num(), 0);
		});

		It("Only members that differ from the default are exported", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestCount = 6;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			TestEqual("One member", Json->Values.Num(), 1);
			int32 Count = 0;
			TestTrue("testCount present", Json->TryGetNumberField(TEXT("testCount"), Count));
			TestEqual("testCount", Count, 6);
		});

		It("A member set to zero is exported because its default is non-zero", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestCount = 0;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			int32 Count = -1;
			TestTrue("testCount present", Json->TryGetNumberField(TEXT("testCount"), Count));
			TestEqual("testCount", Count, 0);
		});

		It("A member explicitly set to its default is omitted", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestCount = 5;
			Source.TestLabel = TEXT("Default");

			TestEqual("No members", ExportOmittingDefaults(*this, Source)->Values.Num(), 0);
		});

		It("A nested struct exports only its members that differ", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestInner.TestA = 9;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			TestEqual("Only the nested struct", Json->Values.Num(), 1);
			const TSharedPtr<FJsonObject>* Inner = nullptr;
			TestTrue("testInner present", Json->TryGetObjectField(TEXT("testInner"), Inner));
			if (Inner)
			{
				TestEqual("Only testA", (*Inner)->Values.Num(), 1);
				int32 A = 0;
				TestTrue("testA present", (*Inner)->TryGetNumberField(TEXT("testA"), A));
				TestEqual("testA", A, 9);
			}
		});

		It("Struct elements of an array are pruned individually", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestInnerArray.AddDefaulted();
			Source.TestInnerArray[0].TestA = 9;
			Source.TestInnerArray.AddDefaulted();

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
			TestTrue("testInnerArray present", Json->TryGetArrayField(TEXT("testInnerArray"), Array));
			if (Array && TestEqual("Both elements kept", Array->Num(), 2))
			{
				const TSharedPtr<FJsonObject> First = (*Array)[0]->AsObject();
				TestTrue("First is an object", First.IsValid());
				if (First)
				{
					TestEqual("First has only testA", First->Values.Num(), 1);
				}
				const TSharedPtr<FJsonObject> Second = (*Array)[1]->AsObject();
				TestTrue("Second is an object", Second.IsValid());
				if (Second)
				{
					TestEqual("Second is empty", Second->Values.Num(), 0);
				}
			}
		});

		It("A set optional is exported even when its value is zero", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestOptionalInt = 0;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			int32 Value = -1;
			TestTrue("testOptionalInt present", Json->TryGetNumberField(TEXT("testOptionalInt"), Value));
			TestEqual("testOptionalInt", Value, 0);
		});

		It("Importing the pruned JSON onto a default-constructed struct restores the source", [this]()
		{
			FJsonObjectConverterDefaultsOuter Source;
			Source.TestCount = 6;
			Source.TestInner.TestB = 7;
			Source.TestInnerArray.AddDefaulted();

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			FJsonObjectConverterDefaultsOuter Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterDefaultsOuter::StaticStruct(), &Target));
			TestEqual("TestCount", Target.TestCount, 6);
			TestEqual("TestLabel is the default", Target.TestLabel, FString(TEXT("Default")));
			TestEqual("TestInner.TestA is the default", Target.TestInner.TestA, 1);
			TestEqual("TestInner.TestB", Target.TestInner.TestB, 7);
			if (TestEqual("TestInnerArray", Target.TestInnerArray.Num(), 1))
			{
				TestEqual("Element TestA is the default", Target.TestInnerArray[0].TestA, 1);
			}
		});

		It("Defaults are derived through the export callback", [this]()
		{
			// An export callback that respells strings: a default must be respelled the same way to compare equal.
			FJsonObjectConverter::CustomExportCallback ExportCb;
			ExportCb.BindLambda([](FProperty* Property, const void* Value) -> TSharedPtr<FJsonValue>
			{
				if (const FStrProperty* StringProperty = CastField<FStrProperty>(Property))
				{
					return MakeShared<FJsonValueString>(StringProperty->GetPropertyValue(Value).ToUpper());
				}
				return nullptr;
			});

			TestEqual("A default-constructed struct omits everything", ExportOmittingDefaults(*this, FJsonObjectConverterDefaultsOuter(), &ExportCb)->Values.Num(), 0);

			FJsonObjectConverterDefaultsOuter Source;
			Source.TestLabel = TEXT("other");
			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source, &ExportCb);
			FString Label;
			TestTrue("testLabel present", Json->TryGetStringField(TEXT("testLabel"), Label));
			TestEqual("testLabel is respelled", Label, FString(TEXT("OTHER")));
		});

		It("Omitted values equal the defaults the schema advertises", [this]()
		{
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FJsonObjectConverterDefaultsOuter::StaticStruct());
			const TSharedPtr<FJsonObject> Properties = FindObject(Schema, { TEXT("properties") });
			if (!TestTrue("Schema has properties", Properties.IsValid()))
			{
				return;
			}
			TestFalse("No member is required", Schema->HasField(TEXT("required")));

			// The default-constructed value of every member, as the unflagged converter exports it.
			const FJsonObjectConverterDefaultsOuter Source;
			TSharedRef<FJsonObject> FullJson = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterDefaultsOuter::StaticStruct(), &Source, FullJson));

			for (const auto& Member : FullJson->Values)
			{
				const TSharedPtr<FJsonObject>* MemberSchema = nullptr;
				if (TestTrue(FString::Printf(TEXT("%s has a schema"), *Member.Key), Properties->TryGetObjectField(Member.Key.ToView(), MemberSchema)))
				{
					const TSharedPtr<FJsonValue> Default = (*MemberSchema)->TryGetField(TEXT("default"));
					if (TestTrue(FString::Printf(TEXT("%s advertises a default"), *Member.Key), Default.IsValid()))
					{
						TestTrue(FString::Printf(TEXT("%s default matches its data"), *Member.Key), FJsonValue::CompareEqual(*Default, *Member.Value));
					}
				}
			}
		});
	});

	//
	// A nested struct's own defaults do not apply where an enclosing struct defaults it to something else:
	// importing leaves omitted members at the destination's value, so they take the enclosing default.
	//
	Describe("Nested struct defaults overridden by an enclosing struct", [this]()
	{
		It("The schema advertises no defaults inside an overridden struct member", [this]()
		{
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FJsonObjectConverterDefaultsOverride::StaticStruct());
			const TSharedPtr<FJsonObject> Inner = FindObject(Schema, { TEXT("properties"), TEXT("testInner") });
			if (!TestTrue("testInner schema", Inner.IsValid())) return;

			// The member's own default is the enclosing struct's value.
			const TSharedPtr<FJsonObject> Default = FindObject(Inner, { TEXT("default") });
			if (TestTrue("testInner advertises a default", Default.IsValid()))
			{
				double A = 0;
				TestTrue("testInner default holds the override", Default->TryGetNumberField(TEXT("testA"), A) && A == 9);
			}

			const TSharedPtr<FJsonObject> InnerA = FindObject(Inner, { TEXT("properties"), TEXT("testA") });
			if (TestTrue("testA schema", InnerA.IsValid()))
			{
				TestFalse("testA advertises no default", InnerA->HasField(TEXT("default")));
			}
			TestFalse("testA is not required", IsRequired(Inner, TEXT("testA")));
			TestFalse("testB is not required", IsRequired(Inner, TEXT("testB")));
		});

		It("The schema advertises no defaults inside overridden fixed-size and TArray elements", [this]()
		{
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FJsonObjectConverterDefaultsOverride::StaticStruct());
			const TSharedPtr<FJsonObject> StaticItems = FindObject(Schema, { TEXT("properties"), TEXT("testStaticInners"), TEXT("items") });
			if (TestTrue("testStaticInners items schema", StaticItems.IsValid()))
			{
				const TSharedPtr<FJsonObject> StaticA = FindObject(StaticItems, { TEXT("properties"), TEXT("testA") });
				if (TestTrue("Static array element testA schema", StaticA.IsValid()))
				{
					TestFalse("Static array element testA advertises no default", StaticA->HasField(TEXT("default")));
				}
				TestFalse("Static array element testA is not required", IsRequired(StaticItems, TEXT("testA")));
			}
			const TSharedPtr<FJsonObject> ArrayItems = FindObject(Schema, { TEXT("properties"), TEXT("testInnerArray"), TEXT("items") });
			if (TestTrue("testInnerArray items schema", ArrayItems.IsValid()))
			{
				const TSharedPtr<FJsonObject> ArrayA = FindObject(ArrayItems, { TEXT("properties"), TEXT("testA") });
				if (TestTrue("Array element testA schema", ArrayA.IsValid()))
				{
					TestFalse("Array element testA advertises no default", ArrayA->HasField(TEXT("default")));
				}
				TestFalse("Array element testA is not required", IsRequired(ArrayItems, TEXT("testA")));
			}
		});

		It("The schema still advertises defaults inside a member that is not overridden", [this]()
		{
			const TSharedPtr<FJsonObject> Schema = FJsonSchemaGenerator::UStructToJsonSchemaObject(FJsonObjectConverterDefaultsOuter::StaticStruct());
			const TSharedPtr<FJsonObject> InnerA = FindObject(Schema, { TEXT("properties"), TEXT("testInner"), TEXT("properties"), TEXT("testA") });
			if (TestTrue("testA schema", InnerA.IsValid()))
			{
				TestTrue("testA advertises its default", InnerA->HasField(TEXT("default")));
			}
		});

		It("A default-constructed struct exports as an empty object", [this]()
		{
			TestEqual("No members", ExportOmittingDefaults(*this, FJsonObjectConverterDefaultsOverride())->Values.Num(), 0);
		});

		It("An overridden struct member is exported in full, so its members are not lost on import", [this]()
		{
			FJsonObjectConverterDefaultsOverride Source;
			Source.TestInner.TestA = 1; // FJsonObjectConverterDefaultsInner's own default, but not the enclosing one

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);
			const TSharedPtr<FJsonObject>* Inner = nullptr;
			if (TestTrue("testInner present", Json->TryGetObjectField(TEXT("testInner"), Inner)))
			{
				TestTrue("testA present", (*Inner)->HasField(TEXT("testA")));
				TestTrue("testB present", (*Inner)->HasField(TEXT("testB")));
			}

			FJsonObjectConverterDefaultsOverride Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterDefaultsOverride::StaticStruct(), &Target));
			TestEqual("TestInner.TestA", Target.TestInner.TestA, 1);
		});

		It("Overridden fixed-size array elements round-trip", [this]()
		{
			FJsonObjectConverterDefaultsOverride Source;
			Source.TestStaticInners[1].TestA = 1;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			FJsonObjectConverterDefaultsOverride Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterDefaultsOverride::StaticStruct(), &Target));
			TestEqual("TestStaticInners[0].TestA", Target.TestStaticInners[0].TestA, 1);
			TestEqual("TestStaticInners[1].TestA", Target.TestStaticInners[1].TestA, 1);
		});

		It("Overridden TArray elements round-trip", [this]()
		{
			FJsonObjectConverterDefaultsOverride Source;
			Source.TestInnerArray[0].TestA = 1;

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);

			FJsonObjectConverterDefaultsOverride Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterDefaultsOverride::StaticStruct(), &Target));
			if (TestEqual("TestInnerArray", Target.TestInnerArray.Num(), 1))
			{
				TestEqual("TestInnerArray[0].TestA", Target.TestInnerArray[0].TestA, 1);
			}
		});

		It("Nothing is omitted below an object root, as its constructor can override nested defaults", [this]()
		{
			UJsonObjectConverterDefaultsObject* Source = NewObject<UJsonObjectConverterDefaultsObject>(GetTransientPackage());
			Source->TestInner.TestA = 1; // FJsonObjectConverterDefaultsInner's own default, but not the object's

			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TestTrue("Export", FJsonObjectConverter::UStructToJsonObject(
				UJsonObjectConverterDefaultsObject::StaticClass(), Source, Json, 0, 0, nullptr,
				EJsonObjectConversionFlags::OmitStructMemberDefaults));

			const TSharedPtr<FJsonObject> Inner = FindObject(Json, { TEXT("testInner") });
			if (TestTrue("testInner present", Inner.IsValid()))
			{
				TestTrue("testA present", Inner->HasField(TEXT("testA")));
				TestTrue("testB present", Inner->HasField(TEXT("testB")));
			}
		});

		It("TMap values are still pruned, as they are rebuilt from default-constructed values", [this]()
		{
			FJsonObjectConverterDefaultsOverride Source;
			Source.TestInnerMap.Add(TEXT("Key"));

			TSharedRef<FJsonObject> Json = ExportOmittingDefaults(*this, Source);
			const TSharedPtr<FJsonObject> Value = FindObject(Json, { TEXT("testInnerMap"), TEXT("Key") });
			if (TestTrue("Map value present", Value.IsValid()))
			{
				TestEqual("Map value is pruned", Value->Values.Num(), 0);
			}

			FJsonObjectConverterDefaultsOverride Target;
			TestTrue("Import", FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterDefaultsOverride::StaticStruct(), &Target));
			const FJsonObjectConverterDefaultsInner* Imported = Target.TestInnerMap.Find(TEXT("Key"));
			if (TestNotNull("Map value imported", Imported))
			{
				TestEqual("TestInnerMap[Key].TestA", Imported->TestA, 1);
			}
		});
	});

	Describe("StrictForImmutableStructs", [this]()
	{
		// {"x": 2} into an FVector, with the given import flags. Y and Z start as 8 and 9.
		auto ImportPartialVector = [](EJsonObjectImportFlags ImportFlags, FVector& OutVector, FText& OutFailReason)
		{
			OutVector = FVector(7.0, 8.0, 9.0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("x"), 2.0);
			return FJsonObjectConverter::JsonObjectToUStruct(
				Json, TBaseStructure<FVector>::Get(), &OutVector, 0, 0, false, &OutFailReason, nullptr, nullptr, ImportFlags);
		};

		It("Keeps the members that are missing from an immutable struct by default", [this, ImportPartialVector]()
		{
			FVector Vector;
			FText FailReason;
			TestTrue("Imported", ImportPartialVector(EJsonObjectImportFlags::None, Vector, FailReason));
			TestEqual("Only X is overwritten", Vector, FVector(2.0, 8.0, 9.0));
		});

		It("Fails on a missing member of an immutable struct when asked to", [this, ImportPartialVector]()
		{
			AddExpectedError(TEXT("Missing JSON value named"), EAutomationExpectedErrorFlags::Contains, 0);
			FVector Vector;
			FText FailReason;
			TestFalse("Rejected", ImportPartialVector(EJsonObjectImportFlags::StrictForImmutableStructs, Vector, FailReason));
			TestTrue("Names the missing member", FailReason.ToString().Contains(TEXT("Missing JSON value named")));
		});

		It("Fails on an empty object for an immutable struct when asked to", [this]()
		{
			AddExpectedError(TEXT("Missing JSON value named"), EAutomationExpectedErrorFlags::Contains, 0);
			FVector Vector(7.0, 8.0, 9.0);
			FText FailReason;
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectToUStruct(
				MakeShared<FJsonObject>(), TBaseStructure<FVector>::Get(), &Vector, 0, 0, false, &FailReason, nullptr, nullptr,
				EJsonObjectImportFlags::StrictForImmutableStructs));
			TestEqual("Value untouched", Vector, FVector(7.0, 8.0, 9.0));
		});

		It("Fails on an incomplete immutable struct nested inside another one", [this]()
		{
			AddExpectedError(TEXT("Missing JSON value named"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			// FTwoVectors is itself immutable, and its V2 is incomplete.
			const TSharedRef<FJsonObject> V1 = MakeShared<FJsonObject>();
			V1->SetNumberField(TEXT("x"), 1.0);
			V1->SetNumberField(TEXT("y"), 2.0);
			V1->SetNumberField(TEXT("z"), 3.0);
			const TSharedRef<FJsonObject> V2 = MakeShared<FJsonObject>();
			V2->SetNumberField(TEXT("x"), 4.0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetObjectField(TEXT("v1"), V1);
			Json->SetObjectField(TEXT("v2"), V2);

			const UScriptStruct* TwoVectorsStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/CoreUObject.TwoVectors"));
			if (!TestNotNull("FTwoVectors is reflected", TwoVectorsStruct))
			{
				return;
			}
			FTwoVectors Value;
			FText FailReason;
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectToUStruct(
				Json, TwoVectorsStruct, &Value, 0, 0, false, &FailReason, nullptr, nullptr,
				EJsonObjectImportFlags::StrictForImmutableStructs));

			V2->SetNumberField(TEXT("y"), 5.0);
			V2->SetNumberField(TEXT("z"), 6.0);
			TestTrue("Accepted once complete", FJsonObjectConverter::JsonObjectToUStruct(
				Json, TwoVectorsStruct, &Value, 0, 0, false, &FailReason, nullptr, nullptr,
				EJsonObjectImportFlags::StrictForImmutableStructs));
			TestEqual("V2 imported", Value.v2, FVector(4.0, 5.0, 6.0));
		});

		It("Leaves a struct that is not immutable lenient", [this]()
		{
			FJsonObjectConverterStrictScalars Target;
			FText FailReason;
			TestTrue("Empty object accepted", FJsonObjectConverter::JsonObjectToUStruct(
				MakeShared<FJsonObject>(), FJsonObjectConverterStrictScalars::StaticStruct(), &Target, 0, 0, false,
				&FailReason, nullptr, nullptr, EJsonObjectImportFlags::StrictForImmutableStructs));
		});
	});

	Describe("EnforceDeclaredBounds", [this]()
	{
		// Imports Json into an FJsonObjectConverterBounds with the given flags, collecting the diagnostics.
		auto ImportBounds = [](const TSharedRef<FJsonObject>& Json, EJsonObjectImportFlags ImportFlags, FJsonObjectConverterBounds& OutTarget, TArray<FJsonImportDiagnostic>& OutDiagnostics)
		{
			FText FailReason;
			return FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterBounds::StaticStruct(), &OutTarget, 0, 0, false, &FailReason, nullptr, &OutDiagnostics, ImportFlags);
		};
		auto ArrayOf = [](std::initializer_list<double> Numbers)
		{
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const double Number : Numbers)
			{
				Values.Add(MakeShared<FJsonValueNumber>(Number));
			}
			return Values;
		};

		It("Does not enforce the bounds by default", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Count"), 42.0);
			Json->SetStringField(TEXT("Label"), TEXT("far too long"));
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported", ImportBounds(Json, EJsonObjectImportFlags::None, Target, Diagnostics));
			TestEqual("Count", Target.Count, 42);
			TestEqual("Label", Target.Label, FString(TEXT("far too long")));
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Accepts values inside the bounds, and at them", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Count"), 10.0);
			Json->SetNumberField(TEXT("Scale"), 0.5);
			Json->SetStringField(TEXT("Label"), TEXT("four"));
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Count", Target.Count, 10);
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Fails on a number above its ClampMax and says so", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Count"), 42.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestTrue("OutOfBounds", Diagnostics[0].Kind == EJsonImportDiagnosticKind::OutOfBounds);
				TestEqual("Path", Diagnostics[0].Path, FString(TEXT("Count")));
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer from 0 to 10, got 42")));
			}
		});

		It("Fails on a number below a lone ClampMin, quoting the number it was given", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Scale"), 0.25);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes a number of at least 0.5, got 0.25")));
			}
		});

		It("Fails on text longer than its MaxLength", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("Label"), TEXT("too long"));
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes at most 4 characters, got 8")));
			}
		});

		It("Checks each TArray element against the bounds the array declares", [this, ImportBounds, ArrayOf]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetArrayField(TEXT("Counts"), ArrayOf({ 1.0, 2.0, 11.0 }));
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Path names the element", Diagnostics[0].Path, FString(TEXT("Counts[2]")));
			}

			Json->SetArrayField(TEXT("Counts"), ArrayOf({ 1.0, 2.0, 10.0 }));
			Diagnostics.Reset();
			TestTrue("Accepted inside the bounds", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Imported", Target.Counts, TArray<int32>({ 1, 2, 10 }));
		});

		It("Checks each TSet element against the bounds the set declares", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			TArray<TSharedPtr<FJsonValue>> Labels;
			Labels.Add(MakeShared<FJsonValueString>(TEXT("ok")));
			Labels.Add(MakeShared<FJsonValueString>(TEXT("too long")));
			Json->SetArrayField(TEXT("Labels"), Labels);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Path names the element", Diagnostics[0].Path, FString(TEXT("Labels[1]")));
			}
		});

		It("Checks the number it was given, not the narrowed value it would store", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			// 300 narrows to 44 in a uint8, which is inside the bound.
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Small"), 300.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer of at most 200, got 300")));
			}

			Json->SetNumberField(TEXT("Small"), 200.0);
			Diagnostics.Reset();
			TestTrue("Accepted at the bound", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Small", static_cast<int32>(Target.Small), 200);
		});

		It("Leaves a property that declares no bounds alone", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Unbounded"), 1000000.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Unbounded", Target.Unbounded, 1000000);
		});

		It("Accepts both limits of an integer type", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Unbounded"), 2147483647.0);
			Json->SetNumberField(TEXT("UnboundedByte"), 255.0);
			Json->SetNumberField(TEXT("UnboundedWide"), 9007199254740992.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported the upper limits", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Unbounded", Target.Unbounded, 2147483647);
			TestEqual("UnboundedByte", static_cast<int32>(Target.UnboundedByte), 255);
			TestEqual("UnboundedWide", Target.UnboundedWide, static_cast<uint64>(9007199254740992));

			Json->SetNumberField(TEXT("Unbounded"), -2147483648.0);
			Json->SetNumberField(TEXT("UnboundedByte"), 0.0);
			TestTrue("Imported the lower limits", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Unbounded", Target.Unbounded, MIN_int32);
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Fails on a number an integer type can't hold instead of narrowing it", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			// 3000000000 narrows to -1294967296 in an int32, which is a value the property can hold.
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Unbounded"), 3000000000.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestTrue("OutOfBounds", Diagnostics[0].Kind == EJsonImportDiagnosticKind::OutOfBounds);
				TestEqual("Path", Diagnostics[0].Path, FString(TEXT("Unbounded")));
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer that fits int32, got 3000000000")));
			}

			// The first number past each limit.
			for (const double Number : { 2147483648.0, -2147483649.0 })
			{
				Json->SetNumberField(TEXT("Unbounded"), Number);
				Diagnostics.Reset();
				TestFalse(*FString::Printf(TEXT("Rejected %.0f"), Number),
					ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
				TestEqual(*FString::Printf(TEXT("One diagnostic for %.0f"), Number), Diagnostics.Num(), 1);
			}
		});

		It("Fails on a number an unsigned integer type can't hold", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;

			// 256 narrows to 0 and -1 to 255 in a uint8.
			for (const double Number : { 256.0, -1.0 })
			{
				Json->SetNumberField(TEXT("UnboundedByte"), Number);
				Diagnostics.Reset();
				TestFalse(*FString::Printf(TEXT("Rejected %.0f for a uint8"), Number),
					ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
				if (TestEqual(*FString::Printf(TEXT("One diagnostic for %.0f"), Number), Diagnostics.Num(), 1))
				{
					TestEqual("Message", Diagnostics[0].Message,
						FString::Printf(TEXT("takes an integer that fits uint8, got %.0f"), Number));
				}
			}

			// 2^64 is the first number a uint64 can't hold, and a negative one never fits.
			Json->RemoveField(TEXT("UnboundedByte"));
			for (const double Number : { 18446744073709551616.0, -1.0 })
			{
				Json->SetNumberField(TEXT("UnboundedWide"), Number);
				Diagnostics.Reset();
				TestFalse(*FString::Printf(TEXT("Rejected %.0f for a uint64"), Number),
					ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
				TestEqual(*FString::Printf(TEXT("One diagnostic for %.0f"), Number), Diagnostics.Num(), 1);
			}
		});

		It("Checks each element of an integer array against the type's range", [this, ImportBounds, ArrayOf]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetArrayField(TEXT("UnboundedInts"), ArrayOf({ 1.0, 3000000000.0 }));
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Path", Diagnostics[0].Path, FString(TEXT("UnboundedInts[1]")));
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer that fits int32, got 3000000000")));
			}

			Json->SetArrayField(TEXT("UnboundedInts"), ArrayOf({ 1.0, 2147483647.0 }));
			Diagnostics.Reset();
			TestTrue("Accepted inside the range", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Imported", Target.UnboundedInts, TArray<int32>({ 1, MAX_int32 }));
		});

		It("Refuses a number far outside any integer type without storing it", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			// Casting 1e300 to an integer is undefined, so the import has to refuse it before it narrows the number.
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Unbounded"), 1e300);
			FJsonObjectConverterBounds Target;
			Target.Unbounded = 7;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Left unwritten", Target.Unbounded, 7);
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestTrue("OutOfBounds", Diagnostics[0].Kind == EJsonImportDiagnosticKind::OutOfBounds);
			}

			Json->SetNumberField(TEXT("Unbounded"), -1e300);
			Diagnostics.Reset();
			TestFalse("Rejected the negative", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("One diagnostic for the negative", Diagnostics.Num(), 1);
		});

		It("Fails on a number an enum's underlying type can't hold", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			// 256 narrows to 0 in the uint8 under the enum, which is a value the enum has.
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Mode"), 256.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestTrue("OutOfBounds", Diagnostics[0].Kind == EJsonImportDiagnosticKind::OutOfBounds);
				TestEqual("Path", Diagnostics[0].Path, FString(TEXT("Mode")));
			}

			Json->SetNumberField(TEXT("Mode"), 1.0);
			Diagnostics.Reset();
			TestTrue("Accepted a number the type holds", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestTrue("Imported", Target.Mode == EJsonObjectConverterTestEnum::Beta);

			// Without the flag the number narrows as before.
			Json->SetNumberField(TEXT("Mode"), 257.0);
			Diagnostics.Reset();
			TestTrue("Narrowed without the flag", ImportBounds(Json, EJsonObjectImportFlags::None, Target, Diagnostics));
			TestTrue("Narrowed as before", Target.Mode == EJsonObjectConverterTestEnum::Beta);
		});

		It("Accepts a number an import callback converted into the type's range", [this]()
		{
			// The callback turns 1000, which a uint8 can't hold, into 1, which it can. What counts is what it stored.
			const FJsonObjectConverter::CustomImportCallback Callback = FJsonObjectConverter::CustomImportCallback::CreateLambda(
				[](const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* Value)
				{
					const FByteProperty* ByteProperty = CastField<FByteProperty>(Property);
					double Number = 0.0;
					if (ByteProperty && JsonValue->TryGetNumber(Number) && Number == 1000.0)
					{
						ByteProperty->SetIntPropertyValue(Value, static_cast<int64>(1));
						return true;
					}
					return false;
				});

			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("UnboundedByte"), 1000.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			FText FailReason;
			TestTrue("Imported", FJsonObjectConverter::JsonObjectToUStruct(
				Json, FJsonObjectConverterBounds::StaticStruct(), &Target, 0, 0, false, &FailReason, &Callback, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			TestEqual("Stored what the callback converted", static_cast<int32>(Target.UnboundedByte), 1);
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Stores a uint64 from 2^63 up as given instead of casting it through int64", [this, ImportBounds]()
		{
			// 2^63 + 2048 is the first number past 2^63 that a double can tell apart from it.
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			for (const uint64 Expected : { 9223372036854775808ull, 9223372036854777856ull, 18446744073709549568ull })
			{
				Json->SetNumberField(TEXT("UnboundedWide"), static_cast<double>(Expected));
				Target.UnboundedWide = 0;
				Diagnostics.Reset();
				TestTrue(*FString::Printf(TEXT("Imported %llu"), Expected),
					ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
				TestEqual(*FString::Printf(TEXT("Stored %llu"), Expected), Target.UnboundedWide, Expected);
				TestEqual(*FString::Printf(TEXT("No diagnostics for %llu"), Expected), Diagnostics.Num(), 0);
			}
		});

		It("Reports a declared bound in preference to the type's range", [this, ImportBounds]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Count"), 3000000000.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer from 0 to 10, got 3000000000")));
			}
		});

		It("Still truncates a fractional number inside the type's range", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Unbounded"), 1.9);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported", ImportBounds(Json, EJsonObjectImportFlags::EnforceDeclaredBounds, Target, Diagnostics));
			TestEqual("Truncated", Target.Unbounded, 1);
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Leaves the narrowing alone without the flag", [this, ImportBounds]()
		{
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("UnboundedByte"), 300.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestTrue("Imported", ImportBounds(Json, EJsonObjectImportFlags::None, Target, Diagnostics));
			TestEqual("Narrowed as before", static_cast<int32>(Target.UnboundedByte), 44);
			TestEqual("No diagnostics", Diagnostics.Num(), 0);
		});

		It("Is forwarded by JsonObjectToUStruct's templated overload", [this]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("Count"), 42.0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectToUStruct(
				Json, &Target, 0, 0, false, nullptr, nullptr, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			TestEqual("One diagnostic", Diagnostics.Num(), 1);

			Diagnostics.Reset();
			TestTrue("Accepted without the flag", FJsonObjectConverter::JsonObjectToUStruct(Json, &Target, 0, 0, false, nullptr, nullptr, &Diagnostics));
			TestEqual("Imported", Target.Count, 42);
		});

		It("Is forwarded by JsonObjectStringToUStruct", [this]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unable to deserialize"), EAutomationExpectedErrorFlags::Contains, 0);
			FJsonObjectConverterBounds Target;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectStringToUStruct(
				FString(TEXT("{\"Label\":\"too long\"}")), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestTrue("OutOfBounds", Diagnostics[0].Kind == EJsonImportDiagnosticKind::OutOfBounds);
			}

			Diagnostics.Reset();
			TestTrue("Accepted inside the bounds", FJsonObjectConverter::JsonObjectStringToUStruct(
				FString(TEXT("{\"Label\":\"four\",\"Counts\":[0,10]}")), &Target, 0, 0, false, nullptr, nullptr, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			TestEqual("Label", Target.Label, FString(TEXT("four")));
			TestEqual("Counts", Target.Counts, TArray<int32>({ 0, 10 }));
		});

		It("Is forwarded by JsonArrayStringToUStruct and JsonArrayToUStruct", [this]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Unable to convert element"), EAutomationExpectedErrorFlags::Contains, 0);
			AddExpectedError(TEXT("Error parsing one of the elements"), EAutomationExpectedErrorFlags::Contains, 0);
			TArray<FJsonObjectConverterBounds> Targets;
			TArray<FJsonImportDiagnostic> Diagnostics;
			TestFalse("Rejected", FJsonObjectConverter::JsonArrayStringToUStruct(
				FString(TEXT("[{\"Count\":1},{\"Count\":11}]")), &Targets, 0, 0, false, nullptr, nullptr, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			if (TestEqual("One diagnostic", Diagnostics.Num(), 1))
			{
				TestEqual("Message", Diagnostics[0].Message, FString(TEXT("takes an integer from 0 to 10, got 11")));
			}

			Diagnostics.Reset();
			TestTrue("Accepted inside the bounds", FJsonObjectConverter::JsonArrayStringToUStruct(
				FString(TEXT("[{\"Count\":1},{\"Count\":10}]")), &Targets, 0, 0, false, nullptr, nullptr, &Diagnostics, EJsonObjectImportFlags::EnforceDeclaredBounds));
			TestEqual("Imported", Targets.Num(), 2);
		});
	});

	Describe("bStrictMode missing members", [this]()
	{
		It("Fails when a member after the last present key is missing", [this]()
		{
			AddExpectedError(TEXT("Missing JSON value named"), EAutomationExpectedErrorFlags::Contains, 0);
			// X is the only key and the first member, so Y and Z used to go unchecked.
			FVector Vector(7.0, 8.0, 9.0);
			FText FailReason;
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("x"), 2.0);
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectToUStruct(
				Json, TBaseStructure<FVector>::Get(), &Vector, 0, 0, true, &FailReason));
			TestTrue("Names the missing member", FailReason.ToString().Contains(TEXT("Missing JSON value named")));
		});

		It("Fails on an empty object", [this]()
		{
			AddExpectedError(TEXT("Missing JSON value named"), EAutomationExpectedErrorFlags::Contains, 0);
			FVector Vector(7.0, 8.0, 9.0);
			FText FailReason;
			TestFalse("Rejected", FJsonObjectConverter::JsonObjectToUStruct(
				MakeShared<FJsonObject>(), TBaseStructure<FVector>::Get(), &Vector, 0, 0, true, &FailReason));
		});

		It("Accepts an object with every member", [this]()
		{
			FVector Vector;
			const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetNumberField(TEXT("x"), 1.0);
			Json->SetNumberField(TEXT("y"), 2.0);
			Json->SetNumberField(TEXT("z"), 3.0);
			TestTrue("Accepted", FJsonObjectConverter::JsonObjectToUStruct(Json, TBaseStructure<FVector>::Get(), &Vector, 0, 0, true));
			TestEqual("Imported", Vector, FVector(1.0, 2.0, 3.0));
		});
	});

	Describe("FVariant", [this]()
	{
		// Exports a variant member and returns its JSON value
		auto Export = [](const FVariant& Value) -> TSharedPtr<FJsonValue>
		{
			FJsonObjectConverterVariant Source;
			Source.TestVariant = Value;
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterVariant::StaticStruct(), &Source, Json);
			return Json->TryGetField(TEXT("testVariant"));
		};

		// Imports a JSON value into a variant member that held "previous"
		auto Import = [](const TSharedPtr<FJsonValue>& Value, FVariant& OutVariant) -> bool
		{
			TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetField(TEXT("testVariant"), Value);
			FJsonObjectConverterVariant Target;
			Target.TestVariant = FString(TEXT("previous"));
			const bool bImported = FJsonObjectConverter::JsonObjectToUStruct(Json, FJsonObjectConverterVariant::StaticStruct(), &Target);
			OutVariant = Target.TestVariant;
			return bImported;
		};

		It("Exports the held value as a plain JSON value", [this, Export]()
		{
			TSharedPtr<FJsonValue> Json = Export(FVariant());
			TestTrue("Empty is null", Json.IsValid() && Json->Type == EJson::Null);

			Json = Export(FVariant(FString(TEXT("NVDEC"))));
			TestTrue("String", Json.IsValid() && Json->Type == EJson::String && Json->AsString() == TEXT("NVDEC"));

			Json = Export(FVariant(int32(7)));
			TestTrue("int32", Json.IsValid() && Json->Type == EJson::Number && Json->AsNumber() == 7.0);

			Json = Export(FVariant(MAX_int64));
			int64 LargeValue = 0;
			TestTrue("int64 stays exact", Json.IsValid() && Json->TryGetNumber(LargeValue) && LargeValue == MAX_int64);

			Json = Export(FVariant(true));
			TestTrue("bool", Json.IsValid() && Json->Type == EJson::Boolean && Json->AsBool());

			Json = Export(FVariant(TArray<uint8>({ 1, 255 })));
			TestTrue("Byte array is an array", Json.IsValid() && Json->Type == EJson::Array && Json->AsArray().Num() == 2);

			Json = Export(FVariant(FIntPoint(8, 5)));
			const TSharedPtr<FJsonObject> Object = Json.IsValid() && Json->Type == EJson::Object ? Json->AsObject() : nullptr;
			if (TestTrue("IntPoint is an object", Object.IsValid()))
			{
				TestEqual("_structType", Object->GetStringField(TEXT("_structType")), TBaseStructure<FIntPoint>::Get()->GetPathName());
				TestEqual("x", static_cast<int32>(Object->GetNumberField(TEXT("x"))), 8);
				TestEqual("y", static_cast<int32>(Object->GetNumberField(TEXT("y"))), 5);
			}
		});

		It("Fails to export a variant type that has no JSON form", [this]()
		{
			AddExpectedError(TEXT("has no JSON form"), EAutomationExpectedErrorFlags::Contains, 2);
			AddExpectedError(TEXT("Unhandled property type"), EAutomationExpectedErrorFlags::Contains, 2);

			// An enum variant holds only the underlying byte, not the enum type its name would come from
			const FVariant NoJsonForm[] = { FVariant(FNetworkGUID::CreateFromIndex(1, false)), FVariant(TEnumAsByte<ESearchCase::Type>(ESearchCase::IgnoreCase)) };
			for (const FVariant& Value : NoJsonForm)
			{
				FJsonObjectConverterVariant Source;
				Source.TestVariant = Value;
				TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
				TestFalse("Export fails", FJsonObjectConverter::UStructToJsonObject(FJsonObjectConverterVariant::StaticStruct(), &Source, Json));
			}
		});

		It("Converts a UFUNCTION's FVariant argument and return value", [this]()
		{
			UFunction* Function = UJsonObjectConverterVariantFunctionObject::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UJsonObjectConverterVariantFunctionObject, EchoVariant));
			if (!Function)
			{
				AddError(TEXT("EchoVariant not found"));
				return;
			}
			UJsonObjectConverterVariantFunctionObject* Object = NewObject<UJsonObjectConverterVariantFunctionObject>();

			const TSharedRef<FJsonObject> IntPointJson = MakeShared<FJsonObject>();
			IntPointJson->SetStringField(TEXT("_structType"), TBaseStructure<FIntPoint>::Get()->GetPathName());
			IntPointJson->SetNumberField(TEXT("x"), 8);
			IntPointJson->SetNumberField(TEXT("y"), 5);
			const TSharedPtr<FJsonValue> Arguments[] =
			{
				MakeShared<FJsonValueNull>(),
				MakeShared<FJsonValueBoolean>(true),
				MakeShared<FJsonValueNumber>(7.0),
				MakeShared<FJsonValueNumber>(2.5),
				MakeShared<FJsonValueNumberString>(TEXT("9223372036854775807")),
				MakeShared<FJsonValueString>(TEXT("NVDEC")),
				MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>({ MakeShared<FJsonValueNumber>(1.0), MakeShared<FJsonValueNumber>(255.0) })),
				MakeShared<FJsonValueObject>(IntPointJson),
			};
			for (const TSharedPtr<FJsonValue>& Argument : Arguments)
			{
				FString ArgumentText;
				FJsonSerializer::Serialize(Argument, FString(), TJsonWriterFactory<>::Create(&ArgumentText));

				const TSharedRef<FJsonObject> Call = MakeShared<FJsonObject>();
				Call->SetField(TEXT("inVariant"), Argument);
				FStructOnScope Parameters(Function);
				TestTrue(*FString::Printf(TEXT("%s imports as the argument"), *ArgumentText),
					FJsonObjectConverter::JsonObjectToUStruct(Call, Function, Parameters.GetStructMemory()));

				Object->ProcessEvent(Function, Parameters.GetStructMemory());

				const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
				TestTrue(*FString::Printf(TEXT("%s: the return value exports"), *ArgumentText),
					FJsonObjectConverter::UStructToJsonObject(Function, Parameters.GetStructMemory(), Result, CPF_ReturnParm));
				const TSharedPtr<FJsonValue> Returned = Result->TryGetField(TEXT("returnValue"));
				TestTrue(*FString::Printf(TEXT("%s is returned"), *ArgumentText), Returned.IsValid() && FJsonValue::CompareEqual(*Returned, *Argument));
			}
		});

		It("Imports null, booleans, numbers and strings", [this, Import]()
		{
			// As for any member, a null member value is skipped and leaves the variant as it was
			FVariant Value;
			TestTrue("null member", Import(MakeShared<FJsonValueNull>(), Value));
			TestTrue("null member leaves the value", Value.GetType() == EVariantTypes::String && Value.GetValue<FString>() == TEXT("previous"));

			// Imported directly, null empties the variant
			FJsonObjectConverterVariant Direct;
			Direct.TestVariant = FString(TEXT("previous"));
			FProperty* Property = FJsonObjectConverterVariant::StaticStruct()->FindPropertyByName(TEXT("TestVariant"));
			TestTrue("null value", Property && FJsonObjectConverter::JsonValueToUProperty(MakeShared<FJsonValueNull>(), Property, &Direct.TestVariant));
			TestTrue("null value empties", Direct.TestVariant.IsEmpty());

			TestTrue("bool", Import(MakeShared<FJsonValueBoolean>(true), Value));
			TestTrue("bool type", Value.GetType() == EVariantTypes::Bool && Value.GetValue<bool>());

			TestTrue("whole number", Import(MakeShared<FJsonValueNumber>(42.0), Value));
			TestTrue("whole number is Int64", Value.GetType() == EVariantTypes::Int64 && Value.GetValue<int64>() == 42);

			TestTrue("uint64 max", Import(MakeShared<FJsonValueNumberString>(TEXT("18446744073709551615")), Value));
			TestTrue("uint64 max is an exact UInt64", Value.GetType() == EVariantTypes::UInt64 && Value.GetValue<uint64>() == MAX_uint64);

			// The edges of the int64 range, where the integer parsers saturate
			TestTrue("int64 max", Import(MakeShared<FJsonValueNumberString>(TEXT("9223372036854775807")), Value));
			TestTrue("int64 max is an exact Int64", Value.GetType() == EVariantTypes::Int64 && Value.GetValue<int64>() == MAX_int64);
			TestTrue("just above int64", Import(MakeShared<FJsonValueNumberString>(TEXT("9223372036854775808")), Value));
			TestTrue("just above int64 is an exact UInt64", Value.GetType() == EVariantTypes::UInt64 && Value.GetValue<uint64>() == static_cast<uint64>(MAX_int64) + 1);
			TestTrue("int64 min", Import(MakeShared<FJsonValueNumberString>(TEXT("-9223372036854775808")), Value));
			TestTrue("int64 min is an exact Int64", Value.GetType() == EVariantTypes::Int64 && Value.GetValue<int64>() == MIN_int64);
			TestTrue("just below int64", Import(MakeShared<FJsonValueNumberString>(TEXT("-9223372036854775809")), Value));
			TestTrue("just below int64 is a Double", Value.GetType() == EVariantTypes::Double);

			TestTrue("fraction", Import(MakeShared<FJsonValueNumber>(2.5), Value));
			TestTrue("fraction is Double", Value.GetType() == EVariantTypes::Double && Value.GetValue<double>() == 2.5);

			TestTrue("string", Import(MakeShared<FJsonValueString>(TEXT("text")), Value));
			TestTrue("string type", Value.GetType() == EVariantTypes::String && Value.GetValue<FString>() == TEXT("text"));
		});

		It("Imports back what it exports, including byte arrays and core structs", [this, Export, Import]()
		{
			const TArray<FVariant> Values = {
				FVariant(FString(TEXT("NVDEC"))),
				FVariant(true),
				FVariant(MAX_int64),
				FVariant(2.5),
				FVariant(TArray<uint8>({ 0, 7, 255 })),
				FVariant(FIntPoint(8, 5)),
				FVariant(FVector(1.0, 2.5, -3.0)),
			};
			for (const FVariant& Source : Values)
			{
				FVariant RoundTrip;
				const FString What = FString::Printf(TEXT("Variant type %d"), static_cast<int32>(Source.GetType()));
				TestTrue(*(What + TEXT(" imports")), Import(Export(Source), RoundTrip));
				const bool bSame = RoundTrip == Source;
				TestTrue(*(What + TEXT(" comes back unchanged")), bSame);
			}
		});

		It("Refuses JSON that has no variant form", [this, Import]()
		{
			AddExpectedErrorPlain(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 0);

			TSharedRef<FJsonObject> NoType = MakeShared<FJsonObject>();
			NoType->SetNumberField(TEXT("x"), 1);
			FVariant Value;
			TestFalse("Object without _structType", Import(MakeShared<FJsonValueObject>(NoType), Value));

			TSharedRef<FJsonObject> NotCore = MakeShared<FJsonObject>();
			NotCore->SetStringField(TEXT("_structType"), FJsonObjectConverterPrimitives::StaticStruct()->GetPathName());
			TestFalse("Object whose _structType a variant cannot hold", Import(MakeShared<FJsonValueObject>(NotCore), Value));

			TArray<TSharedPtr<FJsonValue>> NotBytes = { MakeShared<FJsonValueNumber>(256.0) };
			TestFalse("Array with a value above 255", Import(MakeShared<FJsonValueArray>(NotBytes), Value));

			TArray<TSharedPtr<FJsonValue>> Fractions = { MakeShared<FJsonValueNumber>(1.4) };
			TestFalse("Array with a fraction", Import(MakeShared<FJsonValueArray>(Fractions), Value));
		});
	});
}

#endif
