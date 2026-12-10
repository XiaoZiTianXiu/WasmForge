// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnumConverterTest.h"

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "Dom/JsonValue.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/JsonSchema.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "Tests/ToolCallTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

BEGIN_DEFINE_SPEC(FToolsetEnumConverterSpec, "AIAssistant.ToolsetRegistry.EnumConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetEnumConverterSpec)

void FToolsetEnumConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;
	using UE::ToolsetRegistry::TestHelpers::TestHasObjectField;

	It(TEXT("Rejects an out-of-range numeric enum value"), [this]()
	{
		// EToolsetEditCondMode has only Off(0)/On(1); 7 is undefined and would otherwise be
		// written to the enum raw by the default numeric import path.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(7), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestTrue(TEXT("Error names the enum"),
			Handler.GetException().Contains(TEXT("not a valid value for enum EToolsetEditCondMode")));
		TestEqual(TEXT("Value unchanged on reject"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::Off));
	});

	It(TEXT("Accepts a valid numeric enum value"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop)) return;
		TestEqual(TEXT("Starts Off"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::Off));
		TestTrue(TEXT("Accepted"), JsonDataToProperty(
			MakeShared<FJsonValueNumber>(static_cast<int>(EToolsetEditCondMode::On)), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is On"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::On));
	});

	It(TEXT("Accepts a valid enum name string"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop)) return;
		TestEqual(TEXT("Starts Off"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::Off));
		TestTrue(TEXT("Accepted"), JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("On")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is On"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::On));
	});

	It(TEXT("Accepts a signed enum name that resolves to -1"), [this]()
	{
		// GetValueByNameString would return -1 (== INDEX_NONE) for this enumerator, so name import
		// must resolve by index to accept it.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("SignedProp"));
		if (!TestNotNull(TEXT("SignedProp"), Prop)) return;
		TestTrue(TEXT("Accepts name"), JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Invalid")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is -1"), static_cast<int64>(Out.SignedProp), static_cast<int64>(-1));
	});

	It(TEXT("Accepts an enum value by its DisplayName"), [this]()
	{
		// EToolsetJsonDisplay::Ground has UMETA(DisplayName="Walking"); a user referring to the editor
		// label should resolve to Ground.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		TestTrue(TEXT("Accepts DisplayName"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Walking")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is Ground"), static_cast<int64>(Out.DisplayProp),
			static_cast<int64>(EToolsetJsonDisplay::Ground));
	});

	It(TEXT("Still accepts the identifier for a DisplayName enum"), [this]()
	{
		// The DisplayName fallback must not break identifier resolution.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		TestTrue(TEXT("Accepts identifier"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Air")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is Air"), static_cast<int64>(Out.DisplayProp),
			static_cast<int64>(EToolsetJsonDisplay::Air));
	});

	It(TEXT("Accepts a real enumerator whose value collides with a trailing alias"), [this]()
	{
		// Alias (value 1) is declared after MAX; a position-based sentinel check would misidentify
		// Alias as MAX and reject this value.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		TestTrue(TEXT("Accepted"), JsonDataToProperty(MakeShared<FJsonValueNumber>(1), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is Air"), static_cast<int64>(Out.DisplayProp),
			static_cast<int64>(EToolsetJsonDisplay::Air));
	});

	It(TEXT("Rejects a MAX sentinel that isn't the last enumerator"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(3), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.DisplayProp), static_cast<int64>(EToolsetJsonDisplay::Ground));
	});

	It(TEXT("Accepts a real enumerator whose value collides with the sentinel's own value"), [this]()
	{
		// VisibleTwinOfMax shares MAX's value; a value-keyed (not index-keyed) sentinel check must
		// still accept it.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AliasedValuesProp"));
		if (!TestNotNull(TEXT("AliasedValuesProp"), Prop)) return;
		TestTrue(TEXT("Accepted"), JsonDataToProperty(
			MakeShared<FJsonValueNumber>(static_cast<int64>(EToolsetJsonAliasedValues::MAX)), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is written"), static_cast<int64>(Out.AliasedValuesProp),
			static_cast<int64>(EToolsetJsonAliasedValues::MAX));
	});

	It(TEXT("Accepts the sentinel's own DisplayName when its value has a settable alias"), [this]()
	{
		// "Sentinel" (MAX's DisplayName) doesn't match any identifier, so this resolves via
		// IndexByDisplayName; acceptance is then decided by the resolved value alone, same as the
		// numeric path above, so VisibleTwinOfMax's holder makes it settable.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AliasedValuesProp"));
		if (!TestNotNull(TEXT("AliasedValuesProp"), Prop)) return;
		TestTrue(TEXT("Accepted"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Sentinel")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is written"), static_cast<int64>(Out.AliasedValuesProp),
			static_cast<int64>(EToolsetJsonAliasedValues::MAX));
	});

	It(TEXT("Accepts a real enumerator whose value collides with an earlier Hidden twin"), [this]()
	{
		// VisibleTwinOfHidden shares HiddenEntry's value; GetIndexByValue returns HiddenEntry's index
		// first, but this value must still be accepted.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AliasedValuesProp"));
		if (!TestNotNull(TEXT("AliasedValuesProp"), Prop)) return;
		TestTrue(TEXT("Accepted"), JsonDataToProperty(
			MakeShared<FJsonValueNumber>(static_cast<int64>(EToolsetJsonAliasedValues::HiddenEntry)), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is written"), static_cast<int64>(Out.AliasedValuesProp),
			static_cast<int64>(EToolsetJsonAliasedValues::HiddenEntry));
	});

	It(TEXT("Valid-values message lists a trailing alias but omits the sentinel"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(99), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		// Case-sensitive to avoid matching unrelated text like "maximum".
		TestTrue(TEXT("Lists Alias"),
			Handler.GetException().Contains(TEXT("Alias"), ESearchCase::CaseSensitive));
		TestFalse(TEXT("Omits MAX"),
			Handler.GetException().Contains(TEXT("MAX"), ESearchCase::CaseSensitive));
	});

	It(TEXT("Advertises meaningfully-different DisplayNames in the schema description"), [this]()
	{
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* DisplayField = nullptr;
		if (!TestTrue(TEXT("displayProp"),
			(*Properties)->TryGetObjectField(TEXT("displayProp"), DisplayField)) || !DisplayField) return;
		FString Description;
		(*DisplayField)->TryGetStringField(TEXT("description"), Description);
		TestTrue(TEXT("Mentions Walking"), Description.Contains(TEXT("Walking")));
		TestTrue(TEXT("Mentions Flying"), Description.Contains(TEXT("Flying")));
		// Water is UMETA(Hidden): its DisplayName must not be advertised.
		TestFalse(TEXT("Omits hidden Swimming"), Description.Contains(TEXT("Swimming")));
	});

	It(TEXT("Omits Hidden enumerators from the schema enum value list"), [this]()
	{
		// Water is UMETA(Hidden); the advertised value list must offer only the selectable identifiers
		// so the agent is never shown a value it cannot set.
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* DisplayField = nullptr;
		if (!TestTrue(TEXT("displayProp"),
			(*Properties)->TryGetObjectField(TEXT("displayProp"), DisplayField)) || !DisplayField) return;
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("enum"), (*DisplayField)->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Offers Ground"), Names.Contains(TEXT("Ground")));
		TestTrue(TEXT("Offers Air"), Names.Contains(TEXT("Air")));
		TestFalse(TEXT("Omits hidden Water"), Names.Contains(TEXT("Water")));
	});

	It(TEXT("Omits the MAX sentinel from the schema enum value list even when it isn't Hidden"), [this]()
	{
		// MAX isn't Hidden, so this must come from the sentinel-specific check, not the Hidden filter.
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* DisplayField = nullptr;
		if (!TestTrue(TEXT("displayProp"),
			(*Properties)->TryGetObjectField(TEXT("displayProp"), DisplayField)) || !DisplayField) return;
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("enum"), (*DisplayField)->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Offers Alias"), Names.Contains(TEXT("Alias")));
		TestFalse(TEXT("Omits MAX"), Names.Contains(TEXT("MAX")));
	});

	It(TEXT("Emits a settable name when a default resolves to the sentinel's value"), [this]()
	{
		// TestEnum's default is MAX; the advertised "default" must not be MAX's own (omitted) name.
		UFunction* Function = UToolsetJsonEnumDefaultTestObject::StaticClass()->FindFunctionByName(TEXT("TestDefaults"));
		if (!TestNotNull(TEXT("Function"), Function)) return;
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ParamSchema = TestHasObjectField(
			*this, Schema, TEXT("Function schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("testEnum") });
		if (!ParamSchema) return;
		FString Default;
		if (!TestTrue(TEXT("Has default"), ParamSchema->TryGetStringField(TEXT("default"), Default))) return;
		TestNotEqual(TEXT("Default isn't the sentinel's own name"), Default, FString(TEXT("MAX")));
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("Has enum list"), ParamSchema->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Default is a member of its own enum list"), Names.Contains(Default));
		// A defaulted parameter's "default" is computed separately from its "enum" list; this
		// confirms the list is still filtered the same way an undefaulted property's is.
		TestFalse(TEXT("Omits MAX"), Names.Contains(TEXT("MAX")));
		TestFalse(TEXT("Omits Hidden HiddenEntry"), Names.Contains(TEXT("HiddenEntry")));
	});

	It(TEXT("Omits the default entirely when it resolves to a value with no settable holder"), [this]()
	{
		// TestUnsettableEnum's default (MAX) has no alias here, so there's no settable name to give
		// it; "default" must be omitted rather than set to "MAX" or to a type-mismatched null.
		UFunction* Function =
			UToolsetJsonEnumDefaultTestObject::StaticClass()->FindFunctionByName(TEXT("TestDefaults"));
		if (!TestNotNull(TEXT("Function"), Function)) return;
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ParamSchema = TestHasObjectField(
			*this, Schema, TEXT("Function schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("testUnsettableEnum") });
		if (!ParamSchema) return;
		TestFalse(TEXT("Has no default field"), ParamSchema->HasField(TEXT("default")));
	});

	It(TEXT("Resolves a default that legitimately equals -1"), [this]()
	{
		// TestSignedEnum's default (Invalid = -1) exercises the value/-1 ambiguity in
		// GetValueByNameString.
		UFunction* Function =
			UToolsetJsonEnumDefaultTestObject::StaticClass()->FindFunctionByName(TEXT("TestDefaults"));
		if (!TestNotNull(TEXT("Function"), Function)) return;
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ParamSchema = TestHasObjectField(
			*this, Schema, TEXT("Function schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("testSignedEnum") });
		if (!ParamSchema) return;
		FString Default;
		if (!TestTrue(TEXT("Has default"), ParamSchema->TryGetStringField(TEXT("default"), Default))) return;
		TestEqual(TEXT("Default names Invalid"), Default, FString(TEXT("Invalid")));
	});

	It(TEXT("Omits a Flags enum default whose only holder is the positionally-last enumerator"), [this]()
	{
		UFunction* Function =
			UToolsetJsonEnumDefaultTestObject::StaticClass()->FindFunctionByName(TEXT("TestFlagsDefault"));
		if (!TestNotNull(TEXT("Function"), Function)) return;
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ParamSchema = TestHasObjectField(
			*this, Schema, TEXT("Function schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("testFlagsEnum") });
		if (!ParamSchema) return;
		TestFalse(TEXT("Has no default field"), ParamSchema->HasField(TEXT("default")));
	});

	It(TEXT("Emits a bitmask default's settable alias, not an earlier Hidden declaration"), [this]()
	{
		// HiddenEntry and VisibleTwinOfHidden share a value; GetIndexByValue would find HiddenEntry
		// first (declared first), but the settable alias is the one that must be advertised.
		UFunction* Function =
			UToolsetJsonEnumDefaultTestObject::StaticClass()->FindFunctionByName(TEXT("TestFlagsDefault"));
		if (!TestNotNull(TEXT("Function"), Function)) return;
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ParamSchema = TestHasObjectField(
			*this, Schema, TEXT("Function schema"),
			TArray<FString>{ TEXT("inputSchema"), TEXT("properties"), TEXT("testBitmaskAliasedEnum") });
		if (!ParamSchema) return;
		FString Default;
		if (!TestTrue(TEXT("Has default"), ParamSchema->TryGetStringField(TEXT("default"), Default))) return;
		TestEqual(TEXT("Default names the settable alias"), Default, FString(TEXT("VisibleTwinOfHidden")));
	});

	It(TEXT("Rejects a Hidden enumerator by identifier"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Water")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		// The rejection message must not advertise the hidden value it just refused.
		TestFalse(TEXT("Error omits Water"), Handler.GetException().Contains(TEXT("Water")));
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.DisplayProp), static_cast<int64>(EToolsetJsonDisplay::Ground));
	});

	It(TEXT("Rejects a Hidden enumerator by DisplayName"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Swimming")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.DisplayProp), static_cast<int64>(EToolsetJsonDisplay::Ground));
	});

	It(TEXT("Rejects a Hidden enumerator by number"), [this]()
	{
		// EToolsetJsonDisplay::Water == 2; IsValidEnumValue accepts it, so the Hidden guard is what
		// rejects it.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("DisplayProp"));
		if (!TestNotNull(TEXT("DisplayProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(2), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.DisplayProp), static_cast<int64>(EToolsetJsonDisplay::Ground));
	});

	It(TEXT("Rejects the auto-generated _MAX enum sentinel"), [this]()
	{
		// EToolsetEditCondMode is {Off=0, On=1}; UHT adds a hidden _MAX=2 that IsValidEnumValue
		// accepts. Without an explicit guard the sentinel would be written -- the value most
		// likely to hit a default-less switch.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(2), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::Off));
	});

	It(TEXT("Validates an enum-backed byte (TEnumAsByte) property"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("ByteEnumProp"));
		if (!TestNotNull(TEXT("ByteEnumProp"), Prop)) return;
		TestTrue(TEXT("Accepts valid"), JsonDataToProperty(MakeShared<FJsonValueNumber>(1), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is Beta"), static_cast<int64>(Out.ByteEnumProp.GetValue()),
			static_cast<int64>(EToolsetJsonByteEnum::Beta));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(9), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects out-of-range"), bOk);
	});

	It(TEXT("Accepts a valid bitflags combination"), [this]()
	{
		// First|Second = 3 is not a single enumerator but is a legal bitflags combination.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsProp"));
		if (!TestNotNull(TEXT("FlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts combination"), JsonDataToProperty(MakeShared<FJsonValueNumber>(3), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.FlagsProp), static_cast<int64>(3));
	});

	It(TEXT("Accepts a composite enumerator's own value on import"), [this]()
	{
		// EToolsetJsonBitflagsComposite declares ReadWrite = 3 with no separate Read/Write bits;
		// the whole value must match the composite directly rather than requiring each bit to
		// have its own enumerator.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("CompositeFlagsProp"));
		if (!TestNotNull(TEXT("CompositeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts by number"), JsonDataToProperty(MakeShared<FJsonValueNumber>(3), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.CompositeFlagsProp), static_cast<int64>(3));
		TestTrue(TEXT("Accepts by name"), JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("ReadWrite")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.CompositeFlagsProp), static_cast<int64>(3));
	});

	It(TEXT("Exports a composite enumerator's value by its own name"), [this]()
	{
		// Before the whole-value check, export would decompose 3 into bits 1 and 2, find no
		// individual holder for either (only the composite ReadWrite=3 is named), and fail.
		FToolsetBScalarStruct In;
		In.CompositeFlagsProp = EToolsetJsonBitflagsComposite::ReadWrite;
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has compositeFlagsProp string"),
			Data->TryGetStringField(TEXT("compositeFlagsProp"), FieldValue));
		TestEqual(TEXT("Names the composite"), FieldValue, FString(TEXT("ReadWrite")));
	});

	It(TEXT("Accepts a composite enumerator combined with an unrelated flag"), [this]()
	{
		// ReadWrite(3) | Execute(4) = 7 matches no single enumerator, but is fully covered by the
		// composite ReadWrite plus Execute -- so it's importable, and exports the same way.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("CompositeFlagsProp"));
		if (!TestNotNull(TEXT("CompositeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepted"), JsonDataToProperty(MakeShared<FJsonValueNumber>(7), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 7"), static_cast<int64>(Out.CompositeFlagsProp), static_cast<int64>(7));

		FToolsetBScalarStruct In;
		In.CompositeFlagsProp = Out.CompositeFlagsProp;
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has compositeFlagsProp string"),
			Data->TryGetStringField(TEXT("compositeFlagsProp"), FieldValue));
		TestEqual(TEXT("Names ReadWrite | Execute"), FieldValue, FString(TEXT("ReadWrite | Execute")));
	});

	It(TEXT("Exports a signed enum's top-bit flag by name, not as extra undefined bits"), [this]()
	{
		// GetSignedIntPropertyValue widens int32 to int64 via sign extension; TopBit (INT32_MIN)
		// would otherwise appear to also set every bit from 32 to 63.
		FToolsetBScalarStruct In;
		In.SignedFlagsProp = EToolsetJsonSignedFlags::TopBit;
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has signedFlagsProp string"),
			Data->TryGetStringField(TEXT("signedFlagsProp"), FieldValue));
		TestEqual(TEXT("Names TopBit"), FieldValue, FString(TEXT("TopBit")));
	});

	It(TEXT("Exports a signed enum's top-bit flag combined with another flag"), [this]()
	{
		FToolsetBScalarStruct In;
		In.SignedFlagsProp = static_cast<EToolsetJsonSignedFlags>(
			static_cast<int32>(EToolsetJsonSignedFlags::Alpha) | static_cast<int32>(EToolsetJsonSignedFlags::TopBit));
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has signedFlagsProp string"),
			Data->TryGetStringField(TEXT("signedFlagsProp"), FieldValue));
		TestEqual(TEXT("Names Alpha | TopBit"), FieldValue, FString(TEXT("Alpha | TopBit")));
	});

	It(TEXT("Re-imports a signed enum's exported top-bit-plus-flag combination"), [this]()
	{
		// Proves import and export agree on the signed top-bit case, not just that export alone
		// produces a plausible-looking string.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("SignedFlagsProp"));
		if (!TestNotNull(TEXT("SignedFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts Alpha | TopBit"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Alpha | TopBit")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		const int64 Expected = static_cast<int64>(
			static_cast<int32>(EToolsetJsonSignedFlags::Alpha) | static_cast<int32>(EToolsetJsonSignedFlags::TopBit));
		TestEqual(TEXT("Value matches Alpha | TopBit"), static_cast<int64>(Out.SignedFlagsProp), Expected);
	});

	It(TEXT("Rejects a bit-63 numeric value for a bitflags enum"), [this]()
	{
		// INT64_MIN has only bit 63 set and no enumerator; rejected cleanly rather than mishandled.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsProp"));
		if (!TestNotNull(TEXT("FlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(
				MakeShared<FJsonValueNumber>(-9223372036854775808.0), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Rejects an undefined bit in a bitflags enum"), [this]()
	{
		// EToolsetJsonFlags has settable bits 1 and 2 (First|Second = 3) and a Hidden bit 4; the value
		// 8 sets a bit that belongs to no defined flag and must be rejected even though it looks like a
		// combination.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsProp"));
		if (!TestNotNull(TEXT("FlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(8), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects undefined bit"), bOk);
	});

	It(TEXT("Rejects a Hidden bit in a bitflags enum"), [this]()
	{
		// EToolsetJsonFlags::Third (bit 4) is UMETA(Hidden): a defined bit that IsValidEnumValueOrBitfield
		// would accept, but the agent must not be able to set it. First|Second (3) stays settable.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsProp"));
		if (!TestNotNull(TEXT("FlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts First|Second"), JsonDataToProperty(MakeShared<FJsonValueNumber>(3), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(4), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects hidden bit"), bOk);
	});

	It(TEXT("Accepts a bitflags combination as a bitfield string"), [this]()
	{
		// The tests above import First|Second as a number; this exercises the string path, which
		// needs its own bitmask recognition for meta=(Bitflags).
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsProp"));
		if (!TestNotNull(TEXT("FlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts A|B string"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("First | Second")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.FlagsProp), static_cast<int64>(3));
	});

	It(TEXT("Validates a runtime Flags enum as a bitfield"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts Alpha|Beta"), JsonDataToProperty(MakeShared<FJsonValueNumber>(3), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.RuntimeFlagsProp), static_cast<int64>(3));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(16), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects undefined bit 16"), bOk);
	});

	It(TEXT("Accepts a flag bit declared after a MAX-named entry"), [this]()
	{
		// Epsilon (bit 32) is declared after MAX and must stay settable.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts Epsilon alone"), JsonDataToProperty(MakeShared<FJsonValueNumber>(32), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 32"), static_cast<int64>(Out.RuntimeFlagsProp), static_cast<int64>(32));
		TestTrue(TEXT("Accepts Alpha|Epsilon"), JsonDataToProperty(MakeShared<FJsonValueNumber>(33), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 33"), static_cast<int64>(Out.RuntimeFlagsProp), static_cast<int64>(33));
	});

	It(TEXT("Rejects the runtime Flags sentinel's own distinct bit"), [this]()
	{
		// MAX (bit 128) isn't Hidden; only the name-based sentinel exclusion keeps it unsettable.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(128), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Rejects the runtime Flags enum's positionally-last bit"), [this]()
	{
		// TrailingPadding (bit 64) is the last enumerator.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(64), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Omits a runtime Flags enum's positionally-last bit from the schema enum value list"), [this]()
	{
		// TrailingPadding is Hidden, so the Hidden filter alone accounts for this omission.
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* FlagsField = nullptr;
		if (!TestTrue(TEXT("runtimeFlagsProp"),
			(*Properties)->TryGetObjectField(TEXT("runtimeFlagsProp"), FlagsField)) || !FlagsField) return;
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("enum"), (*FlagsField)->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Offers Epsilon"), Names.Contains(TEXT("Epsilon")));
		TestFalse(TEXT("Omits TrailingPadding"), Names.Contains(TEXT("TrailingPadding")));
	});

	It(TEXT("Omits a runtime Flags enum's real, visible positionally-last bit from the schema enum value list"), [this]()
	{
		// VisibleLast isn't the sentinel or Hidden, so only the Flags-specific exclusion catches it.
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* FlagsField = nullptr;
		if (!TestTrue(TEXT("runtimeFlagsVisibleLastProp"),
			(*Properties)->TryGetObjectField(TEXT("runtimeFlagsVisibleLastProp"), FlagsField)) || !FlagsField) return;
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("enum"), (*FlagsField)->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Offers Alpha"), Names.Contains(TEXT("Alpha")));
		TestFalse(TEXT("Omits VisibleLast"), Names.Contains(TEXT("VisibleLast")));
	});

	It(TEXT("Omits a runtime Flags enum's positionally-last DisplayName from the schema description"), [this]()
	{
		// The generic schema pass advertises every meaningfully-different DisplayName; this
		// converter's own filtering must also strip the Flags-specific exclusion from there, not
		// just from the "enum" value list.
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* FlagsField = nullptr;
		if (!TestTrue(TEXT("runtimeFlagsVisibleLastProp"),
			(*Properties)->TryGetObjectField(TEXT("runtimeFlagsVisibleLastProp"), FlagsField)) || !FlagsField) return;
		FString Description;
		(*FlagsField)->TryGetStringField(TEXT("description"), Description);
		TestFalse(TEXT("Omits VisibleLast's DisplayName"), Description.Contains(TEXT("Final Flag")));
	});

	It(TEXT("Accepts a Hidden flag's settable alias resolved via DisplayName"), [this]()
	{
		// "Hidden Entry" (HiddenEntry's nicified DisplayName) doesn't parse as bitfield syntax, so
		// this falls through to IndexByDisplayName, which doesn't exclude Hidden entries; the
		// downstream bitmask check then accepts bit 1 because VisibleTwinOfHidden holds it too.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsAliasedProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsAliasedProp"), Prop)) return;
		TestTrue(TEXT("Accepts DisplayName"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Hidden Entry")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 1"), static_cast<int64>(Out.RuntimeFlagsAliasedProp), static_cast<int64>(1));
	});

	It(TEXT("Rejects a runtime Flags enum's positionally-last bit resolved via DisplayName"), [this]()
	{
		// "Visible Last" also fails bitfield-syntax parsing and falls through to IndexByDisplayName,
		// which doesn't exclude the last enumerator either; the downstream bitmask check rejects it
		// because VisibleLast has no other, settable holder.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsAliasedProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsAliasedProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Visible Last")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Accepts a Hidden flag's authored name via the bitfield-string path because of its settable alias"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsAliasedProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsAliasedProp"), Prop)) return;
		TestTrue(TEXT("Accepts HiddenEntry"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("HiddenEntry")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 1"), static_cast<int64>(Out.RuntimeFlagsAliasedProp), static_cast<int64>(1));
	});

	It(TEXT("Accepts a Bitflags-meta enum's positionally-last bit (no Flags-specific exclusion)"), [this]()
	{
		// VisibleLast (bit 2) is real, visible, and positionally last; the Flags-specific LastIndex
		// exclusion applies only to runtime UENUM(Flags) enums, not meta=(Bitflags) ones.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("FlagsVisibleLastProp"));
		if (!TestNotNull(TEXT("FlagsVisibleLastProp"), Prop)) return;
		TestTrue(TEXT("Accepts VisibleLast"), JsonDataToProperty(MakeShared<FJsonValueNumber>(2), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 2"), static_cast<int64>(Out.FlagsVisibleLastProp), static_cast<int64>(2));
	});

	It(TEXT("Includes a Bitflags-meta enum's positionally-last bit in the schema enum value list"), [this]()
	{
		TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetBScalarStruct::StaticStruct(), false);
		if (!TestTrue(TEXT("Schema"), Schema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!TestTrue(TEXT("properties"), Schema->TryGetObjectField(TEXT("properties"), Properties)) || !Properties) return;
		const TSharedPtr<FJsonObject>* FlagsField = nullptr;
		if (!TestTrue(TEXT("flagsVisibleLastProp"),
			(*Properties)->TryGetObjectField(TEXT("flagsVisibleLastProp"), FlagsField)) || !FlagsField) return;
		const TArray<TSharedPtr<FJsonValue>>* EnumArray = nullptr;
		if (!TestTrue(TEXT("enum"), (*FlagsField)->TryGetArrayField(TEXT("enum"), EnumArray)) || !EnumArray) return;
		TArray<FString> Names;
		for (const TSharedPtr<FJsonValue>& Entry : *EnumArray)
		{
			Names.Add(Entry->AsString());
		}
		TestTrue(TEXT("Offers VisibleLast"), Names.Contains(TEXT("VisibleLast")));
	});

	It(TEXT("Rejects an auto-generated-style _MAX sentinel found via the prefix-fallback lookup"), [this]()
	{
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AutoMaxFlagsProp"));
		if (!TestNotNull(TEXT("AutoMaxFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(4), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Rejects an empty bitfield string instead of silently resolving it to 0"), [this]()
	{
		// EToolsetJsonAutoMaxFlags has no zero-valued entry, so treating "" as a successful parse
		// to 0 would write a value that names nothing.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AutoMaxFlagsProp"));
		if (!TestNotNull(TEXT("AutoMaxFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Raises an error and exports an empty string for a bitmask enum's unnamed zero value"), [this]()
	{
		// EToolsetJsonAutoMaxFlags has no zero-valued entry, so there's no name to give this value.
		// It can only be reached by native code that never gave the property an explicit default
		// (UPROPERTY memory zero-initializes).
		FToolsetBScalarStruct In;
		In.AutoMaxFlagsProp = static_cast<EToolsetJsonAutoMaxFlags>(0);
		TSharedPtr<FJsonObject> Data;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([&Data, &In]()
		{
			Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		});
		TestFalse(TEXT("Raised an error"), Handler.GetException().IsEmpty());
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has autoMaxFlagsProp string"),
			Data->TryGetStringField(TEXT("autoMaxFlagsProp"), FieldValue));
		TestEqual(TEXT("Value is empty"), FieldValue, FString());
	});

	It(TEXT("Rejects a numeric zero for a bitmask enum with no zero-valued entry"), [this]()
	{
		// IsValidEnumValueOrBitfield accepts 0 unconditionally regardless of whether the enum
		// declares it; the settable-holder check here must override that engine quirk.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("AutoMaxFlagsProp"));
		if (!TestNotNull(TEXT("AutoMaxFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(0), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Rejects a Hidden bit in a runtime Flags enum"), [this]()
	{
		// EToolsetJsonRuntimeFlags::Delta (bit 8) is UMETA(Hidden): a defined flag the bitfield validator
		// accepts, but not settable by the agent. Rejected by number and by its authored name; visible
		// combinations stay settable.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts Alpha|Gamma"), JsonDataToProperty(MakeShared<FJsonValueNumber>(5), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bByNumber = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bByNumber]()
		{
			bByNumber = JsonDataToProperty(MakeShared<FJsonValueNumber>(8), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects hidden bit by number"), bByNumber);
		bool bByName = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bByName]()
		{
			bByName = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Delta")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejects hidden bit by name"), bByName);
	});

	It(TEXT("Accepts a runtime Flags combination as a bitfield string"), [this]()
	{
		// "Alpha | Beta" is the engine's bitfield text form (as produced by editor copy-paste); a
		// runtime Flags enum accepts it, unlike the default JSON path which only takes a single name.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		TestTrue(TEXT("Accepts A|B string"), JsonDataToProperty(
			MakeShared<FJsonValueString>(TEXT("Alpha | Beta")), Prop,
			Prop->ContainerPtrToValuePtr<void>(&Out)));
		TestEqual(TEXT("Value is 3"), static_cast<int64>(Out.RuntimeFlagsProp), static_cast<int64>(3));
	});

	It(TEXT("Rejects a bitfield string with an unknown flag"), [this]()
	{
		// One unknown token makes the whole "A | B" string invalid.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("RuntimeFlagsProp"));
		if (!TestNotNull(TEXT("RuntimeFlagsProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueString>(TEXT("Alpha | Bogus")), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});

	It(TEXT("Exports a runtime Flags combination as a bitfield string"), [this]()
	{
		// The default enum export emits an empty string for a combined value; the converter emits the
		// "A | B" bitfield form so the combination round-trips.
		FToolsetBScalarStruct In;
		In.RuntimeFlagsProp = static_cast<EToolsetJsonRuntimeFlags>(3);
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has runtimeFlagsProp string"),
			Data->TryGetStringField(TEXT("runtimeFlagsProp"), FieldValue));
		TestEqual(TEXT("Round-trips as bitfield string"), FieldValue, FString(TEXT("Alpha | Beta")));
	});

	It(TEXT("Exports a bitflags-meta combination as a bitfield string"), [this]()
	{
		// EToolsetJsonFlags has no runtime Flags trait, so the engine's own bit-splitting (gated on
		// EEnumFlags::Flags) would return an empty string for this combined value; the converter
		// splits the bits itself instead of delegating to that engine path.
		FToolsetBScalarStruct In;
		In.FlagsProp = static_cast<EToolsetJsonFlags>(3);
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has flagsProp string"), Data->TryGetStringField(TEXT("flagsProp"), FieldValue));
		TestEqual(TEXT("Round-trips as bitfield string"), FieldValue, FString(TEXT("First | Second")));
	});

	It(TEXT("Exports a bitmask value by its settable alias, not an earlier Hidden declaration"), [this]()
	{
		// HiddenEntry and VisibleTwinOfHidden share a value; GetIndexByValue would find HiddenEntry
		// first (declared first), but the settable alias is the one that must round-trip.
		FToolsetBScalarStruct In;
		In.RuntimeFlagsAliasedProp = static_cast<EToolsetJsonRuntimeFlagsAliased>(1);
		TSharedPtr<FJsonObject> Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has runtimeFlagsAliasedProp string"),
			Data->TryGetStringField(TEXT("runtimeFlagsAliasedProp"), FieldValue));
		TestEqual(TEXT("Names the settable alias"), FieldValue, FString(TEXT("VisibleTwinOfHidden")));
	});

	It(TEXT("Raises an error and exports an empty string for a value with an undefined bit"), [this]()
	{
		// Bit 16 belongs to no enumerator of EToolsetJsonRuntimeFlags; this value could never have
		// been written through this converter's own import validation, only by other C++/BP code.
		// Joining "Alpha" with an empty name for bit 16 would silently produce "Alpha | ", which
		// re-imports to 1 (Alpha alone) with no error -- losing the undefined bit unnoticed.
		FToolsetBScalarStruct In;
		In.RuntimeFlagsProp = static_cast<EToolsetJsonRuntimeFlags>(1 | 16);
		TSharedPtr<FJsonObject> Data;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([&Data, &In]()
		{
			Data = StructToJsonData(FToolsetBScalarStruct::StaticStruct(), &In);
		});
		TestFalse(TEXT("Raised an error"), Handler.GetException().IsEmpty());
		if (!TestTrue(TEXT("Data"), Data.IsValid())) return;
		FString FieldValue;
		TestTrue(TEXT("Has runtimeFlagsProp string"),
			Data->TryGetStringField(TEXT("runtimeFlagsProp"), FieldValue));
		TestEqual(TEXT("Value is empty"), FieldValue, FString());
	});

	It(TEXT("Rejects a fractional numeric enum value"), [this]()
	{
		// 1.9 must not be truncated to 1 (On) and silently accepted.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(1.9), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
		TestEqual(TEXT("Value unchanged"),
			static_cast<int64>(Out.EnumProp), static_cast<int64>(EToolsetEditCondMode::Off));
	});

	It(TEXT("Rejects an integer-valued number that overflows int64"), [this]()
	{
		// 1e300 is integer-valued (passes the fractional guard) but exceeds INT64_MAX; casting it
		// to int64 would be undefined behavior, so it must be rejected before the cast.
		FToolsetBScalarStruct Out;
		FProperty* Prop = FToolsetBScalarStruct::StaticStruct()->FindPropertyByName(TEXT("EnumProp"));
		if (!TestNotNull(TEXT("EnumProp"), Prop)) return;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bOk = true;
		Handler.CaptureErrorsIn([&Out, Prop, &bOk]()
		{
			bOk = JsonDataToProperty(MakeShared<FJsonValueNumber>(1e300), Prop,
				Prop->ContainerPtrToValuePtr<void>(&Out));
		});
		TestFalse(TEXT("Rejected"), bOk);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
