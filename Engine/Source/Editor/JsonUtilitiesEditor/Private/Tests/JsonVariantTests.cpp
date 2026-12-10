// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "JsonVariant.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "JsonObjectConverter.h"
#include "Math/IntPoint.h"
#include "Misc/AutomationTest.h"
#include "Misc/Variant.h"
#include "UObject/Class.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"
#include "UObject/VariantStruct.h"

#if WITH_DEV_AUTOMATION_TESTS

/** A variant type with no JSON form: custom types are only known to the code that registers them. */
struct FJsonVariantTestCustomType
{
	int32 Value = 0;

	friend FArchive& operator<<(FArchive& Ar, FJsonVariantTestCustomType& InValue)
	{
		return Ar << InValue.Value;
	}
};

template<> struct TVariantTraits<FJsonVariantTestCustomType>
{
	static constexpr EVariantTypes GetType() { return static_cast<EVariantTypes>(static_cast<int32>(EVariantTypes::Custom) + 1); }
};

namespace UE::Json::Private::Tests
{
	bool StructToJson(const UScriptStruct* InStruct, const void* InValue, TSharedRef<FJsonObject> OutObject)
	{
		return FJsonObjectConverter::UStructToJsonObject(InStruct, InValue, OutObject);
	}

	bool JsonToStruct(const TSharedRef<FJsonObject>& InObject, const UScriptStruct* InStruct, void* OutValue)
	{
		return FJsonObjectConverter::JsonObjectToUStruct(InObject, InStruct, OutValue);
	}

	TSharedPtr<FJsonValue> Export(const FVariant& InVariant)
	{
		return VariantToJsonValue(InVariant, &StructToJson);
	}

	/** Every core struct type a variant can hold, from the variant types below Custom. */
	TArray<const UScriptStruct*> GetHoldableStructs()
	{
		TArray<const UScriptStruct*> Structs;
		for (int32 Type = 0; Type < static_cast<int32>(EVariantTypes::Custom); ++Type)
		{
			if (const UScriptStruct* Struct = UE::Variant::GetStructForType(static_cast<EVariantTypes>(Type)))
			{
				Structs.Add(Struct);
			}
		}
		return Structs;
	}

	/** A variant holding a zeroed value of InStruct: zero is a valid value of every core math struct. */
	FVariant MakeZeroedStructVariant(const UScriptStruct* InStruct)
	{
		FStructOnScope StructValue(InStruct);
		FMemory::Memzero(StructValue.GetStructMemory(), InStruct->GetStructureSize());
		FVariant Variant;
		UE::Variant::SetStructValue(Variant, InStruct, StructValue.GetStructMemory());
		return Variant;
	}
}

BEGIN_DEFINE_SPEC(FJsonVariantSpec,
	"System.Engine.JsonUtilities.JsonVariant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	TUniquePtr<FStructProperty> VariantProperty;

	/** Imports InJsonValue into a variant that held "previous", and returns whether the import succeeded. */
	bool Import(const TSharedPtr<FJsonValue>& InJsonValue, FVariant& OutVariant, FText* OutFailReason = nullptr)
	{
		OutVariant = FVariant(FString(TEXT("previous")));
		return UE::Json::Private::JsonValueToVariant(InJsonValue, *VariantProperty, OutVariant, OutFailReason, &UE::Json::Private::Tests::JsonToStruct);
	}

	/** Imports a number written as InText, as the JSON reader keeps it. */
	FVariant ImportNumberText(const TCHAR* InText)
	{
		FVariant Variant;
		Import(MakeShared<FJsonValueNumberString>(FString(InText)), Variant);
		return Variant;
	}

END_DEFINE_SPEC(FJsonVariantSpec)

void FJsonVariantSpec::Define()
{
	using namespace UE::Json::Private;
	using namespace UE::Json::Private::Tests;

	BeforeEach([this]()
	{
		VariantProperty = MakeUnique<FStructProperty>(FFieldVariant(), FName(TEXT("TestVariant")));
		VariantProperty->Struct = TBaseStructure<FVariant>::Get();
	});

	AfterEach([this]()
	{
		VariantProperty.Reset();
	});

	Describe("IsVariantStruct and IsVariantProperty", [this]()
	{
		It("Recognize FVariant only", [this]()
		{
			TestTrue("FVariant struct", IsVariantStruct(TBaseStructure<FVariant>::Get()));
			TestFalse("IntPoint struct", IsVariantStruct(TBaseStructure<FIntPoint>::Get()));
			TestFalse("No struct", IsVariantStruct(nullptr));

			TestTrue("FVariant property", IsVariantProperty(VariantProperty.Get()));
			const TUniquePtr<FStructProperty> IntPointProperty = MakeUnique<FStructProperty>(FFieldVariant(), FName(TEXT("TestIntPoint")));
			IntPointProperty->Struct = TBaseStructure<FIntPoint>::Get();
			TestFalse("IntPoint property", IsVariantProperty(IntPointProperty.Get()));
			TestFalse("No property", IsVariantProperty(nullptr));
		});
	});

	Describe("VariantToJsonValue", [this]()
	{
		It("Exports null, booleans and text", [this]()
		{
			TSharedPtr<FJsonValue> Json = Export(FVariant());
			TestTrue("Empty is null", Json.IsValid() && Json->Type == EJson::Null);

			Json = Export(FVariant(true));
			TestTrue("true", Json.IsValid() && Json->Type == EJson::Boolean && Json->AsBool());
			Json = Export(FVariant(false));
			TestTrue("false", Json.IsValid() && Json->Type == EJson::Boolean && !Json->AsBool());

			Json = Export(FVariant(FString(TEXT("NVDEC"))));
			TestTrue("String", Json.IsValid() && Json->Type == EJson::String && Json->AsString() == TEXT("NVDEC"));
			Json = Export(FVariant(FName(TEXT("Electra"))));
			TestTrue("Name is a string", Json.IsValid() && Json->Type == EJson::String && Json->AsString() == TEXT("Electra"));
			Json = Export(FVariant(ANSICHAR('A')));
			TestTrue("ANSICHAR is a one-character string", Json.IsValid() && Json->Type == EJson::String && Json->AsString() == TEXT("A"));
			Json = Export(FVariant(WIDECHAR(TEXT('Z'))));
			TestTrue("WIDECHAR is a one-character string", Json.IsValid() && Json->Type == EJson::String && Json->AsString() == TEXT("Z"));
		});

		It("Exports every integer type exactly", [this]()
		{
			auto TestInteger = [this]<typename T>(const TCHAR* What, T Value)
			{
				const TSharedPtr<FJsonValue> Json = Export(FVariant(Value));
				T Exported = 0;
				TestTrue(What, Json.IsValid() && Json->Type == EJson::Number && Json->TryGetNumber(Exported) && Exported == Value);
			};
			TestInteger(TEXT("int8"), int8(-5));
			TestInteger(TEXT("int16"), int16(-300));
			TestInteger(TEXT("int32 minimum"), MIN_int32);
			TestInteger(TEXT("int64 minimum"), MIN_int64);
			TestInteger(TEXT("int64 maximum"), MAX_int64);
			TestInteger(TEXT("uint8"), uint8(255));
			TestInteger(TEXT("uint16"), uint16(65535));
			TestInteger(TEXT("uint32 maximum"), MAX_uint32);
			TestInteger(TEXT("uint64 maximum"), MAX_uint64);
		});

		It("Exports floats and doubles as numbers", [this]()
		{
			TSharedPtr<FJsonValue> Json = Export(FVariant(1.5f));
			TestTrue("float", Json.IsValid() && Json->Type == EJson::Number && Json->AsNumber() == 1.5);
			Json = Export(FVariant(0.1));
			TestTrue("double", Json.IsValid() && Json->Type == EJson::Number && Json->AsNumber() == 0.1);
		});

		It("Exports byte arrays element by element", [this]()
		{
			TSharedPtr<FJsonValue> Json = Export(FVariant(TArray<uint8>({ 0, 7, 255 })));
			if (TestTrue("Byte array is an array", Json.IsValid() && Json->Type == EJson::Array))
			{
				TArray<int32> Bytes;
				for (const TSharedPtr<FJsonValue>& Item : Json->AsArray())
				{
					Bytes.Add(static_cast<int32>(Item->AsNumber()));
				}
				TestTrue("Bytes", Bytes == TArray<int32>({ 0, 7, 255 }));
			}

			Json = Export(FVariant(TArray<uint8>()));
			TestTrue("Empty byte array is an empty array", Json.IsValid() && Json->Type == EJson::Array && Json->AsArray().IsEmpty());
		});

		It("Exports a core struct as an object with its _structType and fields", [this]()
		{
			const UScriptStruct* ReceivedStruct = nullptr;
			const TSharedPtr<FJsonValue> Json = VariantToJsonValue(FVariant(FIntPoint(8, 5)),
				[&ReceivedStruct](const UScriptStruct* InStruct, const void* InValue, TSharedRef<FJsonObject> OutObject)
				{
					ReceivedStruct = InStruct;
					return StructToJson(InStruct, InValue, OutObject);
				});
			TestTrue("The callback gets the IntPoint struct", ReceivedStruct == TBaseStructure<FIntPoint>::Get());
			const TSharedPtr<FJsonObject> Object = Json.IsValid() && Json->Type == EJson::Object ? Json->AsObject() : nullptr;
			if (TestTrue("IntPoint is an object", Object.IsValid()))
			{
				TestEqual("_structType", Object->GetStringField(TEXT("_structType")), TBaseStructure<FIntPoint>::Get()->GetPathName());
				TestEqual("x", static_cast<int32>(Object->GetNumberField(TEXT("x"))), 8);
				TestEqual("y", static_cast<int32>(Object->GetNumberField(TEXT("y"))), 5);
			}
		});

		It("Exports every core struct a variant can hold", [this]()
		{
			const TArray<const UScriptStruct*> Structs = GetHoldableStructs();
			TestTrue("Core structs found", Structs.Num() > 0);
			for (const UScriptStruct* Struct : Structs)
			{
				const TSharedPtr<FJsonValue> Json = Export(MakeZeroedStructVariant(Struct));
				const TSharedPtr<FJsonObject> Object = Json.IsValid() && Json->Type == EJson::Object ? Json->AsObject() : nullptr;
				TestTrue(*FString::Printf(TEXT("%s is an object with its _structType"), *Struct->GetName()),
					Object.IsValid() && Object->GetStringField(TEXT("_structType")) == Struct->GetPathName());
			}
		});

		It("Returns no value when the struct callback fails", [this]()
		{
			const TSharedPtr<FJsonValue> Json = VariantToJsonValue(FVariant(FIntPoint(8, 5)),
				[](const UScriptStruct*, const void*, TSharedRef<FJsonObject>) { return false; });
			TestFalse("No value", Json.IsValid());
		});

		It("Has no JSON form for enum, network GUID and custom types", [this]()
		{
			AddExpectedError(TEXT("of type Enum, which has no JSON form"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("of type NetworkGUID, which has no JSON form"), EAutomationExpectedErrorFlags::Contains, 1);
			AddExpectedError(TEXT("of type Custom\\+1, which has no JSON form"), EAutomationExpectedErrorFlags::Contains, 1);
			TestFalse("Enum", Export(FVariant(TEnumAsByte<ESearchCase::Type>(ESearchCase::IgnoreCase))).IsValid());
			TestFalse("NetworkGUID", Export(FVariant(FNetworkGUID::CreateFromIndex(1, false))).IsValid());
			TestFalse("Custom type", Export(FVariant(FJsonVariantTestCustomType{ 3 })).IsValid());
		});
	});

	Describe("JsonValueToVariant", [this]()
	{
		It("Imports null, booleans and strings", [this]()
		{
			FVariant Variant;
			TestTrue("null imports", Import(MakeShared<FJsonValueNull>(), Variant));
			TestTrue("null is Empty", Variant.IsEmpty());

			TestTrue("bool imports", Import(MakeShared<FJsonValueBoolean>(true), Variant));
			TestTrue("bool", Variant.GetType() == EVariantTypes::Bool && Variant.GetValue<bool>());

			TestTrue("string imports", Import(MakeShared<FJsonValueString>(TEXT("NVDEC")), Variant));
			TestTrue("string", Variant.GetType() == EVariantTypes::String && Variant.GetValue<FString>() == TEXT("NVDEC"));
		});

		It("Stores an integer value as Int64, or UInt64 above its range, and any other number as Double", [this]()
		{
			FVariant Variant;
			Import(MakeShared<FJsonValueNumber>(7.0), Variant);
			TestTrue("7 is Int64", Variant.GetType() == EVariantTypes::Int64 && Variant.GetValue<int64>() == 7);
			Import(MakeShared<FJsonValueNumber>(-7.0), Variant);
			TestTrue("-7 is Int64", Variant.GetType() == EVariantTypes::Int64 && Variant.GetValue<int64>() == -7);
			Import(MakeShared<FJsonValueNumber>(1e19), Variant);
			TestTrue("1e19 is UInt64", Variant.GetType() == EVariantTypes::UInt64 && Variant.GetValue<uint64>() == 10000000000000000000ull);
			Import(MakeShared<FJsonValueNumber>(2.5), Variant);
			TestTrue("2.5 is Double", Variant.GetType() == EVariantTypes::Double && Variant.GetValue<double>() == 2.5);
			Import(MakeShared<FJsonValueNumber>(1e20), Variant);
			TestTrue("1e20 is Double", Variant.GetType() == EVariantTypes::Double && Variant.GetValue<double>() == 1e20);
		});

		It("Reads a number's text exactly, so integer notation alone is an integer", [this]()
		{
			FVariant Variant = ImportNumberText(TEXT("9223372036854775807"));
			TestTrue("int64 maximum", Variant.GetType() == EVariantTypes::Int64 && Variant.GetValue<int64>() == MAX_int64);
			Variant = ImportNumberText(TEXT("-9223372036854775808"));
			TestTrue("int64 minimum", Variant.GetType() == EVariantTypes::Int64 && Variant.GetValue<int64>() == MIN_int64);
			Variant = ImportNumberText(TEXT("9223372036854775808"));
			TestTrue("Above int64 is UInt64", Variant.GetType() == EVariantTypes::UInt64 && Variant.GetValue<uint64>() == 9223372036854775808ull);
			Variant = ImportNumberText(TEXT("18446744073709551615"));
			TestTrue("uint64 maximum", Variant.GetType() == EVariantTypes::UInt64 && Variant.GetValue<uint64>() == MAX_uint64);
			Variant = ImportNumberText(TEXT("18446744073709551616"));
			TestTrue("Above uint64 is Double, not a saturated integer", Variant.GetType() == EVariantTypes::Double);
			Variant = ImportNumberText(TEXT("1000.0"));
			TestTrue("1000.0 is Double", Variant.GetType() == EVariantTypes::Double && Variant.GetValue<double>() == 1000.0);
			Variant = ImportNumberText(TEXT("1e3"));
			TestTrue("1e3 is Double", Variant.GetType() == EVariantTypes::Double && Variant.GetValue<double>() == 1000.0);
		});

		It("Imports an array of bytes as a byte array", [this]()
		{
			FVariant Variant;
			TArray<TSharedPtr<FJsonValue>> Items = { MakeShared<FJsonValueNumber>(0.0), MakeShared<FJsonValueNumber>(7.0), MakeShared<FJsonValueNumber>(255.0) };
			TestTrue("Bytes import", Import(MakeShared<FJsonValueArray>(Items), Variant));
			TestTrue("Byte array", Variant.GetType() == EVariantTypes::ByteArray && Variant.GetValue<TArray<uint8>>() == TArray<uint8>({ 0, 7, 255 }));

			TestTrue("Empty array imports", Import(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>()), Variant));
			TestTrue("Empty byte array", Variant.GetType() == EVariantTypes::ByteArray && Variant.GetValue<TArray<uint8>>().IsEmpty());
		});

		It("Refuses an array that is not bytes, and leaves the variant unchanged", [this]()
		{
			const TSharedPtr<FJsonValue> NotBytes[] =
			{
				MakeShared<FJsonValueNumber>(256.0),
				MakeShared<FJsonValueNumber>(-1.0),
				MakeShared<FJsonValueNumber>(1.5),
				MakeShared<FJsonValueString>(TEXT("1")),
			};
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, static_cast<int32>(UE_ARRAY_COUNT(NotBytes)));
			for (const TSharedPtr<FJsonValue>& Item : NotBytes)
			{
				FVariant Variant;
				FText FailReason;
				TestFalse("Refused", Import(MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>({ Item })), Variant, &FailReason));
				TestFalse("With a reason", FailReason.IsEmpty());
				TestTrue("Unchanged", Variant.GetType() == EVariantTypes::String && Variant.GetValue<FString>() == TEXT("previous"));
			}
		});

		It("Imports a core struct from an object with its _structType", [this]()
		{
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("_structType"), TBaseStructure<FIntPoint>::Get()->GetPathName());
			Object->SetNumberField(TEXT("x"), 8);
			Object->SetNumberField(TEXT("y"), 5);
			FVariant Variant;
			TestTrue("IntPoint imports", Import(MakeShared<FJsonValueObject>(Object), Variant));
			TestTrue("IntPoint", Variant.GetType() == EVariantTypes::IntPoint && Variant.GetValue<FIntPoint>() == FIntPoint(8, 5));
		});

		It("Refuses an object without a _structType a variant can hold, and leaves the variant unchanged", [this]()
		{
			auto MakeObject = [](const TCHAR* InStructType)
			{
				const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
				if (InStructType)
				{
					Object->SetStringField(TEXT("_structType"), InStructType);
				}
				return MakeShared<FJsonValueObject>(Object);
			};
			const TSharedPtr<FJsonValue> Refused[] =
			{
				MakeObject(nullptr),
				MakeObject(TEXT("/Script/CoreUObject.Object")),
				MakeObject(TEXT("/Script/CoreUObject.RandomStream")),
				MakeObject(TEXT("/Script/CoreUObject.NoSuchStruct")),
			};
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, static_cast<int32>(UE_ARRAY_COUNT(Refused)));
			for (const TSharedPtr<FJsonValue>& Json : Refused)
			{
				FVariant Variant;
				FText FailReason;
				TestFalse("Refused", Import(Json, Variant, &FailReason));
				TestFalse("With a reason", FailReason.IsEmpty());
				TestTrue("Unchanged", Variant.GetType() == EVariantTypes::String && Variant.GetValue<FString>() == TEXT("previous"));
			}
		});

		It("Refuses a core struct whose fields do not import", [this]()
		{
			AddExpectedError(TEXT("Unable to import"), EAutomationExpectedErrorFlags::Contains, 1);
			const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
			Object->SetStringField(TEXT("_structType"), TBaseStructure<FIntPoint>::Get()->GetPathName());
			FVariant Variant(FString(TEXT("previous")));
			TestFalse("Refused", JsonValueToVariant(MakeShared<FJsonValueObject>(Object), *VariantProperty, Variant, nullptr,
				[](const TSharedRef<FJsonObject>&, const UScriptStruct*, void*) { return false; }));
			TestTrue("Unchanged", Variant.GetType() == EVariantTypes::String);
		});

		It("Imports back every core struct it exports", [this]()
		{
			for (const UScriptStruct* Struct : GetHoldableStructs())
			{
				const FVariant Source = MakeZeroedStructVariant(Struct);
				FVariant Imported;
				const bool bImported = Import(Export(Source), Imported);
				const bool bMatches = Imported == Source;
				TestTrue(*FString::Printf(TEXT("%s round-trips"), *Struct->GetName()), bImported && bMatches);
			}
		});
	});

	Describe("MakeVariantSchema", [this]()
	{
		It("Allows any JSON value, requires _structType on an object, and limits array items to bytes", [this]()
		{
			const TSharedRef<FJsonObject> Schema = MakeShared<FJsonObject>();
			MakeVariantSchema(Schema);

			TArray<FString> Types;
			Schema->TryGetStringArrayField(TEXT("type"), Types);
			TestTrue("Types", Types == TArray<FString>({ TEXT("null"), TEXT("boolean"), TEXT("integer"), TEXT("number"), TEXT("string"), TEXT("array"), TEXT("object") }));

			TArray<FString> Required;
			Schema->TryGetStringArrayField(TEXT("required"), Required);
			TestTrue("Required", Required == TArray<FString>({ TEXT("_structType") }));

			const TSharedPtr<FJsonObject>* Properties = nullptr;
			const TSharedPtr<FJsonObject>* StructType = nullptr;
			TArray<FString> StructPaths;
			if (Schema->TryGetObjectField(TEXT("properties"), Properties) && Properties
				&& (*Properties)->TryGetObjectField(TEXT("_structType"), StructType) && StructType)
			{
				(*StructType)->TryGetStringArrayField(TEXT("enum"), StructPaths);
			}
			else
			{
				AddError(TEXT("The schema has no _structType property"));
			}
			TArray<FString> ExpectedPaths;
			for (const UScriptStruct* Struct : GetHoldableStructs())
			{
				ExpectedPaths.Add(Struct->GetPathName());
			}
			TestTrue("_structType lists every core struct a variant can hold", StructPaths == ExpectedPaths);

			const TSharedPtr<FJsonObject>* Items = nullptr;
			if (Schema->TryGetObjectField(TEXT("items"), Items) && Items)
			{
				TestEqual("Item type", (*Items)->GetStringField(TEXT("type")), FString(TEXT("integer")));
				TestEqual("Item minimum", (*Items)->GetNumberField(TEXT("minimum")), 0.0);
				TestEqual("Item maximum", (*Items)->GetNumberField(TEXT("maximum")), 255.0);
			}
			else
			{
				AddError(TEXT("The schema has no items"));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
