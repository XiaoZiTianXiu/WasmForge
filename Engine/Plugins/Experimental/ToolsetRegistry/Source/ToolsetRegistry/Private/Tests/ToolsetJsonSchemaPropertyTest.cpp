// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/Parse.h"
#include "Serialization/ArchiveCrc32.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/UnrealType.h"

#include "ToolsetRegistryTestFlags.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ToolAccessMode.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetJsonSchemaProperty.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(
	FToolsetJsonSchemaPropertySpec,
	"AIAssistant.ToolsetRegistry.ToolsetJsonSchemaProperty",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FToolsetJsonSchemaPropertySpec)

// Keep test fixtures out of production name lookup in unity builds.
namespace UE::ToolsetRegistry::Tests::JsonSchemaProperty
{
	// Carries the separators a delimited buffer is scanned for - quotes, a comma, parentheses and
	// a backslash - so a value that is not quoted and escaped cannot survive a round trip.
	const FString SchemaText = TEXT(
		R"json({"description":"a (delimited, \"quoted\") \\ description","name":"Fake.Toolset"})json");

	static FToolsetJsonSchemaProperty MakeSchemaProperty(const FString& Text)
	{
		const TSharedPtr<FJsonObject> Object =
			UE::ToolsetRegistry::Internal::JsonStringToJsonObject(Text);
		return FToolsetJsonSchemaProperty(
			UE::ToolsetRegistry::FToolsetJsonSchema(Object.ToSharedRef()));
	}
}  // namespace

void FToolsetJsonSchemaPropertySpec::Define()
{
	using namespace UE::ToolsetRegistry::Tests::JsonSchemaProperty;

	Describe(TEXT("Reflection equality"), [this]()
	{
		It(TEXT("compares independently parsed schemas by content"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(SchemaText);
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(SchemaText);

			TestTrue(TEXT("Equal schemas are identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("ignores JSON object key order, including nested objects"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(
				TEXT(R"({"name":"Tool","inputSchema":{"type":"object","required":["Target"]}})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"inputSchema":{"required":["Target"],"type":"object"},"name":"Tool"})"));

			TestTrue(TEXT("Reordered objects are identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("detects changed nested content"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(
				TEXT(R"({"inputSchema":{"properties":{"Target":{"type":"string"}}}})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"inputSchema":{"properties":{"Target":{"type":"number"}}}})"));

			TestFalse(TEXT("Different nested schemas are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("distinguishes JSON value types"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(
				TEXT(R"({"default":1})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"default":"1"})"));

			TestFalse(TEXT("A number and a string are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("distinguishes JSON value types inside nested arrays"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(
				TEXT(R"({"inputSchema":{"enum":[1]}})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"inputSchema":{"enum":["1"]}})"));

			TestFalse(TEXT("Nested numeric and string values are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("detects added JSON object fields"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(TEXT(R"({"type":"object"})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"type":"object","additionalProperties":false})"));

			TestFalse(TEXT("Objects with different fields are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("detects different JSON array lengths"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(TEXT(R"({"enum":[1]})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(TEXT(R"({"enum":[1,2]})"));

			TestFalse(TEXT("Arrays with different lengths are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("preserves JSON array order"), [this]()
		{
			const FToolsetJsonSchemaProperty First = MakeSchemaProperty(
				TEXT(R"({"enum":["First","Second"]})"));
			const FToolsetJsonSchemaProperty Second = MakeSchemaProperty(
				TEXT(R"({"enum":["Second","First"]})"));

			TestFalse(TEXT("Reordered arrays are not identical"),
				FToolsetJsonSchemaProperty::StaticStruct()->CompareScriptStruct(
					&First, &Second, PPF_None));
		});

		It(TEXT("distinguishes absent schemas from parsed objects"), [this]()
		{
			const FToolsetJsonSchemaProperty Empty;
			const FToolsetJsonSchemaProperty OtherEmpty;
			const FToolsetJsonSchemaProperty Object = MakeSchemaProperty(TEXT("{}"));
			const UScriptStruct* Struct = FToolsetJsonSchemaProperty::StaticStruct();

			TestTrue(TEXT("Two absent schemas are identical"),
				Struct->CompareScriptStruct(&Empty, &OtherEmpty, PPF_None));
			TestFalse(TEXT("An absent schema differs from an empty object"),
				Struct->CompareScriptStruct(&Empty, &Object, PPF_None));
			TestFalse(TEXT("An empty object differs from an absent schema"),
				Struct->CompareScriptStruct(&Object, &Empty, PPF_None));
			TestFalse(TEXT("A null default does not suppress full export"),
				Struct->CompareScriptStruct(&Empty, nullptr, PPF_None));
		});
	});

	Describe(TEXT("Serialize"), [this]()
	{
		It(TEXT("reports invalid archived JSON without replacing the schema"), [this]()
		{
			FString InvalidText = TEXT("not json");
			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			Writer << InvalidText;

			FToolsetJsonSchemaProperty Loaded = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Loaded.Get().ToJsonString();
			FMemoryReader Reader(Bytes);
			AddExpectedMessagePlain(
				TEXT("Unable to deserialize toolset JSON schema from 'FMemoryReader': invalid JSON."),
				ELogVerbosity::Warning);

			TestTrue(TEXT("The native serializer still handles the value"), Loaded.Serialize(Reader));
			TestTrue(TEXT("Invalid JSON marks the archive erroneous"), Reader.IsError());
			TestEqual(TEXT("Existing schema is preserved"), Loaded.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("preserves the schema when archive data is truncated"), [this]()
		{
			FString Text = SchemaText;
			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			Writer << Text;

			FToolsetJsonSchemaProperty Loaded = MakeSchemaProperty(TEXT(R"({"name":"Existing.Toolset"})"));
			const FString OriginalText = Loaded.Get().ToJsonString();
			FMemoryReader Reader(Bytes);
			Reader.SetLimitSize(Bytes.Num() - 1);

			FToolsetJsonSchemaProperty::StaticStruct()->SerializeItem(Reader, &Loaded, nullptr);

			TestTrue(TEXT("Truncated data marks the archive erroneous"), Reader.IsError());
			TestEqual(TEXT("Existing schema is preserved"), Loaded.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("preserves the schema when the archive has already failed"), [this]()
		{
			TArray<uint8> Bytes;
			FMemoryReader Reader(Bytes);
			Reader.SetError();
			FToolsetJsonSchemaProperty Loaded = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Loaded.Get().ToJsonString();

			TestTrue(TEXT("The native serializer still handles the value"), Loaded.Serialize(Reader));
			TestTrue(TEXT("The archive remains erroneous"), Reader.IsError());
			TestEqual(TEXT("Existing schema is preserved"), Loaded.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("preserves the string archive representation"), [this]()
		{
			FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);
			FString Text = Property.Get().ToJsonString();

			TArray<uint8> ExpectedBytes;
			FMemoryWriter ExpectedWriter(ExpectedBytes);
			ExpectedWriter << Text;

			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			Property.Serialize(Writer);

			TestTrue(TEXT("Schema bytes match the serialized string"), Bytes == ExpectedBytes);
		});

		It(TEXT("contributes content to inspector archives without changing the schema"), [this]()
		{
			FToolsetJsonSchemaProperty First = MakeSchemaProperty(TEXT(R"({"name":"First.Tool"})"));
			FToolsetJsonSchemaProperty Second = MakeSchemaProperty(TEXT(R"({"name":"Other.Tool"})"));
			const FString FirstText = First.Get().ToJsonString();
			const FString SecondText = Second.Get().ToJsonString();

			FArchiveCrc32 FirstArchive;
			FArchiveCrc32 SecondArchive;
			TestFalse(TEXT("CRC archive is not loading"), FirstArchive.IsLoading());
			TestFalse(TEXT("CRC archive is not saving"), FirstArchive.IsSaving());
			FToolsetJsonSchemaProperty::StaticStruct()->SerializeItem(FirstArchive, &First, nullptr);
			FToolsetJsonSchemaProperty::StaticStruct()->SerializeItem(SecondArchive, &Second, nullptr);

			FArchiveCrc32 ExpectedArchive;
			FString ExpectedText = FirstText;
			ExpectedArchive << ExpectedText;

			TestEqual(TEXT("Schema CRC matches its serialized text"),
				FirstArchive.GetCrc(), ExpectedArchive.GetCrc());
			TestNotEqual(TEXT("Different schema contents affect the CRC"),
				FirstArchive.GetCrc(), SecondArchive.GetCrc());
			TestEqual(TEXT("First schema is unchanged"), First.Get().ToJsonString(), FirstText);
			TestEqual(TEXT("Second schema is unchanged"), Second.Get().ToJsonString(), SecondText);
		});

		It(TEXT("does not serialize text during object reference collection"), [this]()
		{
			struct FReferenceCollectorArchive : FArchiveCrc32
			{
				FReferenceCollectorArchive()
				{
					ArIsObjectReferenceCollector = true;
				}
			};

			FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Property.Get().ToJsonString();
			FReferenceCollectorArchive Archive;
			Property.Serialize(Archive);

			TestEqual(TEXT("No text contributed to reference collection"), Archive.GetCrc(), uint32(0));
			TestEqual(TEXT("Schema is unchanged"), Property.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("round-trips a schema through an archive"), [this]()
		{
			FToolsetJsonSchemaProperty Saved = MakeSchemaProperty(SchemaText);

			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			Saved.Serialize(Writer);

			FToolsetJsonSchemaProperty Loaded;
			FMemoryReader Reader(Bytes);
			Loaded.Serialize(Reader);

			TestFalse(TEXT("Valid JSON does not mark the archive erroneous"), Reader.IsError());
			TestEqual(TEXT("Loaded schema"), Loaded.Get().ToJsonString(),
				Saved.Get().ToJsonString());
		});

		It(TEXT("round-trips an empty schema as empty"), [this]()
		{
			FToolsetJsonSchemaProperty Saved;

			TArray<uint8> Bytes;
			FMemoryWriter Writer(Bytes);
			Saved.Serialize(Writer);

			FToolsetJsonSchemaProperty Loaded = MakeSchemaProperty(SchemaText);
			FMemoryReader Reader(Bytes);
			Loaded.Serialize(Reader);

			TestFalse(TEXT("Empty schema text is valid"), Reader.IsError());
			TestTrue(TEXT("Loaded schema is empty"), Loaded.IsEmpty());
		});
	});

	Describe(TEXT("ExportTextItem"), [this]()
	{
		It(TEXT("appends the bare schema to existing text"), [this]()
		{
			const FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);
			const FString Prefix = TEXT("Prefix=");
			FString Exported = Prefix;

			Property.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_None, nullptr);

			TestEqual(TEXT("Existing text is preserved"), Exported,
				Prefix + Property.Get().ToJsonString());
		});

		It(TEXT("appends a quoted token to existing text"), [this]()
		{
			const FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);
			const FString Prefix = TEXT("Prefix=");
			FString Exported = Prefix;

			Property.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_Delimited, nullptr);

			TestTrue(TEXT("Existing text is preserved"), Exported.StartsWith(Prefix));
			FString Unquoted;
			int32 NumCharsRead = 0;
			const FString Token = Exported.RightChop(Prefix.Len());
			if (TestTrue(TEXT("Appended token parses"),
				FParse::QuotedString(*Token, Unquoted, &NumCharsRead)))
			{
				TestEqual(TEXT("The token spans the appended text"), NumCharsRead, Token.Len());
				TestEqual(TEXT("Appended schema"), Unquoted, Property.Get().ToJsonString());
			}
		});

		It(TEXT("preserves array delimiters and preceding elements"), [this]()
		{
			const FStructProperty* Inner = FindFProperty<FStructProperty>(
				FToolsetToolManifestEntry::StaticStruct(),
				GET_MEMBER_NAME_CHECKED(FToolsetToolManifestEntry, JsonSchema));
			if (!TestNotNull(TEXT("Schema property exists"), Inner))
			{
				return;
			}

			const TArray<FToolsetJsonSchemaProperty> Values =
			{
				MakeSchemaProperty(SchemaText),
				FToolsetJsonSchemaProperty(),
				MakeSchemaProperty(TEXT(R"({"name":"Other.Toolset"})"))
			};
			TArray<FString> Elements;
			for (const FToolsetJsonSchemaProperty& Value : Values)
			{
				FString Element;
				Value.ExportTextItem(
					Element, FToolsetJsonSchemaProperty(), nullptr, PPF_Delimited, nullptr);
				Elements.Add(Element);
			}

			const FString Prefix = TEXT("Schemas=");
			FString Exported = Prefix;
			FArrayProperty::ExportTextInnerItem(
				Exported, Inner, Values.GetData(), Values.Num(), nullptr, 0,
				nullptr, PPF_None, nullptr);

			TestEqual(TEXT("Array retains its prefix, delimiters, and all elements"), Exported,
				Prefix + TEXT("(") + FString::Join(Elements, TEXT(",")) + TEXT(")"));
		});

		It(TEXT("writes the bare schema when undelimited"), [this]()
		{
			const FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);

			FString Exported;
			Property.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_None, nullptr);

			TestEqual(TEXT("Exported text"), Exported, Property.Get().ToJsonString());
		});

		It(TEXT("writes one quoted token when delimited"), [this]()
		{
			const FToolsetJsonSchemaProperty Property = MakeSchemaProperty(SchemaText);

			FString Exported;
			Property.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_Delimited, nullptr);

			// One token means a delimited reader consumes the whole export and stops there, so the
			// schema's own quotes have to be escaped rather than ending it early.
			FString Unquoted;
			int32 NumCharsRead = 0;
			if (TestTrue(TEXT("Export parses as a quoted string"),
				FParse::QuotedString(*Exported, Unquoted, &NumCharsRead)))
			{
				TestEqual(TEXT("The token spans the whole export"), NumCharsRead, Exported.Len());
				TestEqual(TEXT("Unescaping yields the schema"), Unquoted,
					Property.Get().ToJsonString());
			}
		});
	});

	Describe(TEXT("ImportTextItem"), [this]()
	{
		It(TEXT("round-trips an undelimited export"), [this]()
		{
			const FToolsetJsonSchemaProperty Exporter = MakeSchemaProperty(SchemaText);

			FString Exported;
			Exporter.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_None, nullptr);

			FToolsetJsonSchemaProperty Imported;
			const TCHAR* Buffer = *Exported;
			TestTrue(TEXT("Import succeeds"),
				Imported.ImportTextItem(Buffer, PPF_None, nullptr, nullptr));
			TestEqual(TEXT("Imported schema"), Imported.Get().ToJsonString(),
				Exporter.Get().ToJsonString());
		});

		It(TEXT("round-trips a delimited export and stops at the closing quote"), [this]()
		{
			const FToolsetJsonSchemaProperty Exporter = MakeSchemaProperty(SchemaText);

			FString Exported;
			Exporter.ExportTextItem(
				Exported, FToolsetJsonSchemaProperty(), nullptr, PPF_Delimited, nullptr);

			// What a sibling property would follow the value with.
			const FString Buffered = Exported + TEXT(",Next=1)");

			FToolsetJsonSchemaProperty Imported;
			const TCHAR* Buffer = *Buffered;
			TestTrue(TEXT("Import succeeds"),
				Imported.ImportTextItem(Buffer, PPF_Delimited, nullptr, nullptr));
			TestEqual(TEXT("Imported schema"), Imported.Get().ToJsonString(),
				Exporter.Get().ToJsonString());
			TestEqual(TEXT("Buffer is left at the sibling"), FString(Buffer), TEXT(",Next=1)"));
		});

		It(TEXT("rejects an unquoted value when delimited"), [this]()
		{
			FToolsetJsonSchemaProperty Imported = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Imported.Get().ToJsonString();
			const TCHAR* Buffer = *SchemaText;
			TestFalse(TEXT("Import fails"),
				Imported.ImportTextItem(Buffer, PPF_Delimited, nullptr, nullptr));
			TestTrue(TEXT("Buffer is unchanged"), Buffer == *SchemaText);
			TestEqual(TEXT("Schema is unchanged"), Imported.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("rejects text that is not json"), [this]()
		{
			const FString NotJson = TEXT("not json");

			FToolsetJsonSchemaProperty Imported = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Imported.Get().ToJsonString();
			const TCHAR* Buffer = *NotJson;
			TestFalse(TEXT("Import fails"),
				Imported.ImportTextItem(Buffer, PPF_None, nullptr, nullptr));
			TestTrue(TEXT("Buffer is unchanged"), Buffer == *NotJson);
			TestEqual(TEXT("Schema is unchanged"), Imported.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("preserves the schema and cursor when quoted JSON is invalid"), [this]()
		{
			const FString NotJson = TEXT("\"not json\"(),Next=1)");
			FToolsetJsonSchemaProperty Imported = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Imported.Get().ToJsonString();
			const TCHAR* Buffer = *NotJson;

			TestFalse(TEXT("Import fails"),
				Imported.ImportTextItem(Buffer, PPF_Delimited, nullptr, nullptr));
			TestTrue(TEXT("Buffer is unchanged"), Buffer == *NotJson);
			TestEqual(TEXT("Schema is unchanged"), Imported.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("does not let reflection accept a suffix after invalid JSON"), [this]()
		{
			const FString NotJson = TEXT("\"not json\"()");
			FToolsetJsonSchemaProperty Imported = MakeSchemaProperty(SchemaText);
			const FString OriginalText = Imported.Get().ToJsonString();

			TestNull(TEXT("Reflection rejects the whole invalid value"),
				FToolsetJsonSchemaProperty::StaticStruct()->ImportText(
					*NotJson, &Imported, nullptr, PPF_Delimited, nullptr,
					TEXT("FToolsetJsonSchemaProperty")));
			TestEqual(TEXT("Schema is unchanged"), Imported.Get().ToJsonString(), OriginalText);
		});

		It(TEXT("reads empty text as an empty schema"), [this]()
		{
			const FString Empty;

			FToolsetJsonSchemaProperty Imported = MakeSchemaProperty(SchemaText);
			const TCHAR* Buffer = *Empty;
			TestTrue(TEXT("Import succeeds"),
				Imported.ImportTextItem(Buffer, PPF_None, nullptr, nullptr));
			TestTrue(TEXT("Imported schema is empty"), Imported.IsEmpty());
		});
	});

	Describe(TEXT("Nested in a manifest entry"), [this]()
	{
		It(TEXT("exports a schema against an empty default"), [this]()
		{
			const FToolsetToolManifestEntry Default;
			FToolsetToolManifestEntry Entry;
			Entry.JsonSchema = MakeSchemaProperty(SchemaText);

			FString Exported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Exported, &Entry, &Default, nullptr, PPF_None, nullptr);

			TestTrue(TEXT("Delta includes JsonSchema"), Exported.Contains(TEXT("JsonSchema=")));
			FToolsetToolManifestEntry Imported = Default;
			TestNotNull(TEXT("Delta import succeeds"),
				FToolsetToolManifestEntry::StaticStruct()->ImportText(
					*Exported, &Imported, nullptr, PPF_None, nullptr,
					TEXT("FToolsetToolManifestEntry")));
			TestEqual(TEXT("Imported schema"), Imported.JsonSchema.Get().ToJsonString(),
				Entry.JsonSchema.Get().ToJsonString());
		});

		It(TEXT("exports a schema that differs from a populated default"), [this]()
		{
			FToolsetToolManifestEntry Default;
			Default.JsonSchema = MakeSchemaProperty(TEXT(R"({"name":"Default.Toolset"})"));
			FToolsetToolManifestEntry Entry = Default;
			Entry.JsonSchema = MakeSchemaProperty(SchemaText);

			FString Exported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Exported, &Entry, &Default, nullptr, PPF_None, nullptr);

			TestTrue(TEXT("Delta includes JsonSchema"), Exported.Contains(TEXT("JsonSchema=")));
			FToolsetToolManifestEntry Imported = Default;
			TestNotNull(TEXT("Delta import succeeds"),
				FToolsetToolManifestEntry::StaticStruct()->ImportText(
					*Exported, &Imported, nullptr, PPF_None, nullptr,
					TEXT("FToolsetToolManifestEntry")));
			TestEqual(TEXT("Imported schema"), Imported.JsonSchema.Get().ToJsonString(),
				Entry.JsonSchema.Get().ToJsonString());
		});

		It(TEXT("exports clearing a populated default schema"), [this]()
		{
			FToolsetToolManifestEntry Default;
			Default.JsonSchema = MakeSchemaProperty(SchemaText);
			const FToolsetToolManifestEntry Entry;

			FString Exported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Exported, &Entry, &Default, nullptr, PPF_None, nullptr);

			TestTrue(TEXT("Delta explicitly clears JsonSchema"),
				Exported.Contains(TEXT("JsonSchema=\"\"")));
			FToolsetToolManifestEntry Imported = Default;
			TestNotNull(TEXT("Delta import succeeds"),
				FToolsetToolManifestEntry::StaticStruct()->ImportText(
					*Exported, &Imported, nullptr, PPF_None, nullptr,
					TEXT("FToolsetToolManifestEntry")));
			TestTrue(TEXT("Imported schema is empty"), Imported.JsonSchema.IsEmpty());
		});

		It(TEXT("omits a schema equal to an independently parsed default"), [this]()
		{
			FToolsetToolManifestEntry Default;
			Default.JsonSchema = MakeSchemaProperty(SchemaText);
			FToolsetToolManifestEntry Entry;
			Entry.JsonSchema = MakeSchemaProperty(SchemaText);

			FString Exported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Exported, &Entry, &Default, nullptr, PPF_None, nullptr);

			TestFalse(TEXT("Delta omits JsonSchema"), Exported.Contains(TEXT("JsonSchema=")));
		});

		It(TEXT("round-trips without consuming the properties that follow it"), [this]()
		{
			FToolsetToolManifestEntry Entry;
			Entry.JsonSchema = MakeSchemaProperty(SchemaText);
			Entry.NullableParams.Add(TEXT("Target"));
			Entry.bRuntimeCallable = true;
			// Not Read: that is the enum's zero value, which a delta export omits entirely, so it
			// could not tell a surviving sibling from a dropped one.
			Entry.AccessMode = EToolAccessMode::Write;

			FString Exported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Exported, &Entry, nullptr, nullptr, PPF_None, nullptr);

			FToolsetToolManifestEntry Imported;
			FToolsetToolManifestEntry::StaticStruct()->ImportText(
				*Exported, &Imported, nullptr, PPF_None, nullptr,
				TEXT("FToolsetToolManifestEntry"));

			// Comparing a re-export covers every sibling at once, and names what differs when the
			// schema runs past its own value and eats one.
			FString Reexported;
			FToolsetToolManifestEntry::StaticStruct()->ExportText(
				Reexported, &Imported, nullptr, nullptr, PPF_None, nullptr);

			TestEqual(TEXT("Re-exporting the imported entry reproduces the export"),
				Reexported, Exported);
			TestEqual(TEXT("Schema"), Imported.JsonSchema.Get().ToJsonString(),
				Entry.JsonSchema.Get().ToJsonString());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
