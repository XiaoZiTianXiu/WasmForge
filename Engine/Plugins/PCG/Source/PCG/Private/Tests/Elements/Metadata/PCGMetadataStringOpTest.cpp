// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/PCGTestsCommon.h"

#include "PCGContext.h"
#include "PCGParamData.h"
#include "Data/PCGBasePointData.h"
#include "Elements/Metadata/PCGMetadataStringOpElement.h"
#include "Metadata/Accessors/PCGAttributeAccessorHelpers.h"

#if WITH_EDITOR

/** Tests for the operation of the Attribute String Op node. */
class FPCGMetadataStringOpTest : public FPCGTestBaseClass
{
	using FPCGTestBaseClass::FPCGTestBaseClass;

protected:
	inline static const FName InputAttributeName = TEXT("InString");
	inline static const FName DelimiterAttributeName = TEXT("InDelimiter");
	inline static const FName OutputAttributeName = TEXT("OutResult");

	/** Attribute set with one entry per value. */
	UPCGParamData* CreateStringParamData(const TArray<FString>& Values, const FName AttributeName)
	{
		UPCGParamData* ParamData = PCGTestsCommon::CreateEmptyParamData();
		check(ParamData);

		FPCGMetadataAttribute<FString>* Attribute = ParamData->Metadata->CreateAttribute<FString>(AttributeName, FString(), /*bAllowsInterpolation=*/false, /*bOverrideParent=*/false);
		check(Attribute);

		for (const FString& Value : Values)
		{
			Attribute->SetValue(ParamData->Metadata->AddEntry(), Value);
		}

		return ParamData;
	}

	/** Point data with one point per value, carrying the input string attribute. */
	UPCGBasePointData* CreateStringPointData(const TArray<FString>& Values, const FName AttributeName)
	{
		UPCGBasePointData* PointData = PCGTestsCommon::CreateEmptyBasePointData();
		check(PointData);

		PointData->SetNumPoints(Values.Num());
		PointData->AllocateProperties(EPCGPointNativeProperties::MetadataEntry);

		FPCGMetadataAttribute<FString>* Attribute = PointData->MutableMetadata()->CreateAttribute<FString>(AttributeName, FString(), /*bAllowsInterpolation=*/false, /*bOverrideParent=*/false);
		check(Attribute);

		TPCGValueRange<PCGMetadataEntryKey> EntryRange = PointData->GetMetadataEntryValueRange();
		for (int32 I = 0; I < Values.Num(); ++I)
		{
			PointData->MutableMetadata()->InitializeOnSet(EntryRange[I]);
			Attribute->SetValue(EntryRange[I], Values[I]);
		}

		return PointData;
	}

	/** The Split-specific settings, defaulted to match the node's own defaults. */
	struct FSplitOptions
	{
		bool bCullEmpty = true;
		bool bTrimWhitespace = true;
		ESearchCase::Type SearchCase = ESearchCase::CaseSensitive;
		EPCGMetadataStringDelimiterMode DelimiterMode = EPCGMetadataStringDelimiterMode::WholeString;
	};

	/** Configures the node for Split and connects the input data plus a single entry delimiter. */
	UPCGMetadataStringOpSettings* SetupSplit(PCGTestsCommon::FTestData& TestData, UPCGData* InInputData, const FString& Delimiter, const FSplitOptions& Options)
	{
		UPCGMetadataStringOpSettings* Settings = PCGTestsCommon::GenerateSettings<UPCGMetadataStringOpSettings>(TestData);
		check(Settings);

		Settings->Operation = EPCGMetadataStringOperation::Split;
		Settings->bCullEmpty = Options.bCullEmpty;
		Settings->bTrimWhitespace = Options.bTrimWhitespace;
		Settings->SearchCase = Options.SearchCase;
		Settings->DelimiterMode = Options.DelimiterMode;
		Settings->InputSource1 = FPCGAttributePropertySelector::CreateAttributeSelector<FPCGAttributePropertyInputSelector>(InputAttributeName);
		Settings->InputSource2 = FPCGAttributePropertySelector::CreateAttributeSelector<FPCGAttributePropertyInputSelector>(DelimiterAttributeName);
		Settings->OutputTarget.SetAttributeName(OutputAttributeName);
		Settings->OutputDataFromPin = Settings->GetInputPinLabel(0);

		FPCGTaggedData& InputTaggedData = TestData.InputData.TaggedData.Emplace_GetRef();
		InputTaggedData.Data = InInputData;
		InputTaggedData.Pin = Settings->GetInputPinLabel(0);

		FPCGTaggedData& DelimiterTaggedData = TestData.InputData.TaggedData.Emplace_GetRef();
		DelimiterTaggedData.Data = CreateStringParamData({Delimiter}, DelimiterAttributeName);
		DelimiterTaggedData.Pin = Settings->GetInputPinLabel(1);

		return Settings;
	}

	static TUniquePtr<FPCGContext> ExecuteSplit(PCGTestsCommon::FTestData& TestData)
	{
		FPCGElementPtr TestElement = TestData.Settings->GetElement();
		TUniquePtr<FPCGContext> Context = TestData.InitializeTestContext();

		while (!TestElement->Execute(Context.Get()))
		{
		}

		return Context;
	}

	/** Reads back the output attribute and compares it entry by entry against the expected token lists. */
	bool ValidateSplitOutput(const FString& What, const FPCGContext* Context, const TArray<TArray<FString>>& ExpectedTokens)
	{
		auto FormatText = [&What](const FString& Text) -> FString { return FString::Printf(TEXT("%s: %s."), *What, *Text); };

		UTEST_EQUAL(*FormatText("Single output produced"), Context->OutputData.TaggedData.Num(), 1);

		const UPCGData* OutputData = Context->OutputData.TaggedData[0].Data;
		UTEST_NOT_NULL(*FormatText("Valid output data"), OutputData);

		const UPCGMetadata* OutputMetadata = OutputData->ConstMetadata();
		UTEST_NOT_NULL(*FormatText("Valid output metadata"), OutputMetadata);

		const FPCGMetadataAttributeBase* Attribute = OutputMetadata->GetConstAttribute(OutputAttributeName);
		UTEST_NOT_NULL(*FormatText("Output attribute was created"), Attribute);
		UTEST_TRUE(*FormatText("Output attribute is an array"), Attribute->GetAttributeDesc().IsArray());
		UTEST_TRUE(*FormatText("Output attribute holds strings"), Attribute->GetAttributeDesc().ValueType == EPCGMetadataTypes::String);

		// Read the values directly from the attribute. Going through an accessor for a container attribute builds a
		// fresh FArrayProperty whose Inner does not match the attribute's, which trips a FScriptArrayHelper check.
		const FPCGAttributePropertySelector OutputSelector = FPCGAttributePropertySelector::CreateAttributeSelector(OutputAttributeName);
		const TUniquePtr<const IPCGAttributeAccessorKeys> Keys = PCGAttributeAccessorHelpers::CreateConstKeys(OutputData, OutputSelector);
		UTEST_TRUE(*FormatText("Output keys are valid"), Keys.IsValid());
		UTEST_EQUAL(*FormatText("Number of output entries"), Keys->GetNum(), ExpectedTokens.Num());

		bool bSuccess = true;

		for (int32 EntryIndex = 0; EntryIndex < ExpectedTokens.Num(); ++EntryIndex)
		{
			const PCGMetadataEntryKey* EntryKey = nullptr;
			UTEST_TRUE(*FormatText(FString::Printf(TEXT("Entry key %d was retrieved"), EntryIndex)), Keys->GetKey(EntryIndex, EntryKey));
			UTEST_NOT_NULL(*FormatText(FString::Printf(TEXT("Entry key %d is valid"), EntryIndex)), EntryKey);

			const TConstArrayView<FString> Tokens = Attribute->GetValueFromItemKey<TConstArrayView<FString>>(*EntryKey);
			UTEST_EQUAL(*FormatText(FString::Printf(TEXT("Number of tokens for entry %d"), EntryIndex)), Tokens.Num(), ExpectedTokens[EntryIndex].Num());

			for (int32 TokenIndex = 0; TokenIndex < ExpectedTokens[EntryIndex].Num(); ++TokenIndex)
			{
				bSuccess &= TestEqual(*FormatText(FString::Printf(TEXT("Token %d of entry %d"), TokenIndex, EntryIndex)), Tokens[TokenIndex], ExpectedTokens[EntryIndex][TokenIndex]);
			}
		}

		return bSuccess;
	}

	/** Runs Split over an attribute set and validates the resulting arrays. */
	bool RunSplitTest(const FString& What, const TArray<FString>& InputValues, const FString& Delimiter, const FSplitOptions& Options, const TArray<TArray<FString>>& ExpectedTokens)
	{
		PCGTestsCommon::FTestData TestData;
		SetupSplit(TestData, CreateStringParamData(InputValues, InputAttributeName), Delimiter, Options);

		const TUniquePtr<FPCGContext> Context = ExecuteSplit(TestData);

		return ValidateSplitOutput(What, Context.Get(), ExpectedTokens);
	}
};

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_Split, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.Split", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_Split::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	bSuccess &= RunSplitTest(TEXT("Multiple tokens"), {TEXT("a,b,c")}, TEXT(","), {}, {{TEXT("a"), TEXT("b"), TEXT("c")}});

	// The delimiter is absent from the input, so the whole string is the only token.
	bSuccess &= RunSplitTest(TEXT("Delimiter not in input"), {TEXT("abc")}, TEXT(","), {}, {{TEXT("abc")}});

	// No delimiter means no split.
	bSuccess &= RunSplitTest(TEXT("Empty delimiter"), {TEXT("a,b,c")}, FString(), {}, {{TEXT("a,b,c")}});

	bSuccess &= RunSplitTest(TEXT("Multi character delimiter"), {TEXT("a::bb::ccc")}, TEXT("::"), {}, {{TEXT("a"), TEXT("bb"), TEXT("ccc")}});

	// Trailing and leading delimiters produce empty tokens, which bCullEmpty governs.
	bSuccess &= RunSplitTest(TEXT("Surrounding delimiters, culled"), {TEXT(",a,")}, TEXT(","), {.bCullEmpty = true}, {{TEXT("a")}});
	bSuccess &= RunSplitTest(TEXT("Surrounding delimiters, kept"), {TEXT(",a,")}, TEXT(","), {.bCullEmpty = false}, {{FString(), TEXT("a"), FString()}});

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitCullEmpty, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitCullEmpty", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitCullEmpty::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Consecutive delimiters.
	bSuccess &= RunSplitTest(TEXT("Consecutive delimiters, culled"), {TEXT("a,,b")}, TEXT(","), {.bCullEmpty = true}, {{TEXT("a"), TEXT("b")}});
	bSuccess &= RunSplitTest(TEXT("Consecutive delimiters, kept"), {TEXT("a,,b")}, TEXT(","), {.bCullEmpty = false}, {{TEXT("a"), FString(), TEXT("b")}});

	// An empty input string is a single empty token, which bCullEmpty then discards.
	bSuccess &= RunSplitTest(TEXT("Empty input, culled"), {FString()}, TEXT(","), {.bCullEmpty = true}, {TArray<FString>{}});
	bSuccess &= RunSplitTest(TEXT("Empty input, kept"), {FString()}, TEXT(","), {.bCullEmpty = false}, {{FString()}});

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitSearchCase, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitSearchCase", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitSearchCase::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Case sensitive is the node default, so only the matching case delimits.
	bSuccess &= RunSplitTest(TEXT("Case sensitive, single character"), {TEXT("aXbxc")}, TEXT("X"), {.SearchCase = ESearchCase::CaseSensitive}, {{TEXT("a"), TEXT("bxc")}});
	bSuccess &= RunSplitTest(TEXT("Ignore case, single character"), {TEXT("aXbxc")}, TEXT("X"), {.SearchCase = ESearchCase::IgnoreCase}, {{TEXT("a"), TEXT("b"), TEXT("c")}});

	// The delimiter case does not have to match the input case either way round.
	bSuccess &= RunSplitTest(TEXT("Case sensitive, delimiter case differs"), {TEXT("aXb")}, TEXT("x"), {.SearchCase = ESearchCase::CaseSensitive}, {{TEXT("aXb")}});
	bSuccess &= RunSplitTest(TEXT("Ignore case, delimiter case differs"), {TEXT("aXb")}, TEXT("x"), {.SearchCase = ESearchCase::IgnoreCase}, {{TEXT("a"), TEXT("b")}});

	// Multi character delimiters compare the same way.
	bSuccess &= RunSplitTest(TEXT("Case sensitive, multi character"), {TEXT("aSEPbsepc")}, TEXT("SEP"), {.SearchCase = ESearchCase::CaseSensitive}, {{TEXT("a"), TEXT("bsepc")}});
	bSuccess &= RunSplitTest(TEXT("Ignore case, multi character"), {TEXT("aSEPbsepc")}, TEXT("SEP"), {.SearchCase = ESearchCase::IgnoreCase}, {{TEXT("a"), TEXT("b"), TEXT("c")}});

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitTrimTokens, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitTrimTokens", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitTrimTokens::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Trimming applies to each token, including the leading and trailing ones.
	bSuccess &= RunSplitTest(TEXT("Padded tokens, trimmed"), {TEXT(" a , b ,c")}, TEXT(","), {.bTrimWhitespace = true}, {{TEXT("a"), TEXT("b"), TEXT("c")}});
	bSuccess &= RunSplitTest(TEXT("Padded tokens, not trimmed"), {TEXT(" a , b ,c")}, TEXT(","), {.bTrimWhitespace = false}, {{TEXT(" a "), TEXT(" b "), TEXT("c")}});

	// Trimming happens before the empty check, so a whitespace only token counts as empty.
	bSuccess &= RunSplitTest(TEXT("Whitespace token, trimmed and culled"), {TEXT("a, ,b")}, TEXT(","), {.bCullEmpty = true, .bTrimWhitespace = true}, {{TEXT("a"), TEXT("b")}});
	bSuccess &= RunSplitTest(TEXT("Whitespace token, trimmed and kept"), {TEXT("a, ,b")}, TEXT(","), {.bCullEmpty = false, .bTrimWhitespace = true}, {{TEXT("a"), FString(), TEXT("b")}});
	bSuccess &= RunSplitTest(TEXT("Whitespace token, not trimmed and culled"), {TEXT("a, ,b")}, TEXT(","), {.bCullEmpty = true, .bTrimWhitespace = false}, {{TEXT("a"), TEXT(" "), TEXT("b")}});

	// Tabs are whitespace too, and a token that is entirely whitespace trims down to nothing.
	bSuccess &= RunSplitTest(TEXT("Tab padding, trimmed"), {TEXT("\ta\t,\tb")}, TEXT(","), {.bTrimWhitespace = true}, {{TEXT("a"), TEXT("b")}});

	// An input that is only whitespace is a single token that trims to empty.
	bSuccess &= RunSplitTest(TEXT("Whitespace input, trimmed and culled"), {TEXT("   ")}, TEXT(","), {.bCullEmpty = true, .bTrimWhitespace = true}, {TArray<FString>{}});
	bSuccess &= RunSplitTest(TEXT("Whitespace input, trimmed and kept"), {TEXT("   ")}, TEXT(","), {.bCullEmpty = false, .bTrimWhitespace = true}, {{FString()}});

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitDelimiterMode, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitDelimiterMode", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitDelimiterMode::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Any Character treats the delimiter as a set, Whole String looks for the sequence as written.
	bSuccess &= RunSplitTest(TEXT("Any character"), {TEXT("a,b;c d")}, TEXT(",; "), {.DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("b"), TEXT("c"), TEXT("d")}});
	bSuccess &= RunSplitTest(TEXT("Whole string, sequence absent"), {TEXT("a,b;c d")}, TEXT(",; "), {.DelimiterMode = EPCGMetadataStringDelimiterMode::WholeString}, {{TEXT("a,b;c d")}});

	// A single character delimiter behaves identically in both modes.
	bSuccess &= RunSplitTest(TEXT("Any character, single character delimiter"), {TEXT("a,b")}, TEXT(","), {.DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("b")}});

	// Adjacent delimiters from the set still produce empty tokens.
	bSuccess &= RunSplitTest(TEXT("Any character, adjacent delimiters culled"), {TEXT("a,;b")}, TEXT(",;"), {.bCullEmpty = true, .DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("b")}});
	bSuccess &= RunSplitTest(TEXT("Any character, adjacent delimiters kept"), {TEXT("a,;b")}, TEXT(",;"), {.bCullEmpty = false, .DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), FString(), TEXT("b")}});

	// The other options compose with Any Character.
	bSuccess &= RunSplitTest(TEXT("Any character, case sensitive"), {TEXT("aXbxc")}, TEXT("X"), {.SearchCase = ESearchCase::CaseSensitive, .DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("bxc")}});
	bSuccess &= RunSplitTest(TEXT("Any character, ignore case"), {TEXT("aXbxc")}, TEXT("X"), {.SearchCase = ESearchCase::IgnoreCase, .DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("b"), TEXT("c")}});
	bSuccess &= RunSplitTest(TEXT("Any character, trimmed"), {TEXT("a , b ; c")}, TEXT(",;"), {.bTrimWhitespace = true, .DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a"), TEXT("b"), TEXT("c")}});

	// The empty delimiter guard applies to both modes.
	bSuccess &= RunSplitTest(TEXT("Any character, empty delimiter"), {TEXT("a,b")}, FString(), {.DelimiterMode = EPCGMetadataStringDelimiterMode::AnyCharacter}, {{TEXT("a,b")}});

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitMultipleEntries, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitMultipleEntries", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitMultipleEntries::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Each entry gets its own array, and the token counts do not have to match.
	const TArray<FString> InputValues = {TEXT("a,b,c"), TEXT("d"), FString(), TEXT("e,f")};
	const TArray<TArray<FString>> ExpectedTokens = {{TEXT("a"), TEXT("b"), TEXT("c")}, {TEXT("d")}, {}, {TEXT("e"), TEXT("f")}};

	bSuccess &= RunSplitTest(TEXT("Attribute set with multiple entries"), InputValues, TEXT(","), {}, ExpectedTokens);

	// Same thing on point data, which writes one array per point.
	{
		PCGTestsCommon::FTestData TestData;
		SetupSplit(TestData, CreateStringPointData(InputValues, InputAttributeName), TEXT(","), {});

		const TUniquePtr<FPCGContext> Context = ExecuteSplit(TestData);

		bSuccess &= ValidateSplitOutput(TEXT("Point data with multiple points"), Context.Get(), ExpectedTokens);
	}

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitDefaultValue, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitDefaultValue", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitDefaultValue::RunTest(const FString& Parameters)
{
	bool bSuccess = true;

	// Before processing the entries, the operation runs once on the inputs' default values and writes the result as
	// the output attribute's default value. Both input defaults are the empty string here, and an empty delimiter
	// means no split, so the default is a single empty token.
	PCGTestsCommon::FTestData TestData;
	SetupSplit(TestData, CreateStringParamData({TEXT("a,b")}, InputAttributeName), TEXT(","), {});

	const TUniquePtr<FPCGContext> Context = ExecuteSplit(TestData);

	bSuccess &= ValidateSplitOutput(TEXT("Split with a default value"), Context.Get(), {{TEXT("a"), TEXT("b")}});

	UTEST_EQUAL("Single output produced", Context->OutputData.TaggedData.Num(), 1);
	const UPCGData* OutputData = Context->OutputData.TaggedData[0].Data;
	UTEST_NOT_NULL("Valid output data", OutputData);

	const FPCGMetadataAttributeBase* Attribute = OutputData->ConstMetadata()->GetConstAttribute(OutputAttributeName);
	UTEST_NOT_NULL("Output attribute was created", Attribute);

	const TConstArrayView<FString> DefaultTokens = Attribute->GetValueFromItemKey<TConstArrayView<FString>>(PCGInvalidEntryKey);
	UTEST_EQUAL("Number of tokens in the default value", DefaultTokens.Num(), 1);
	bSuccess &= TestEqual(TEXT("Default value token"), DefaultTokens[0], FString());

	return bSuccess;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGMetadataStringOp_SplitInvalidOutputTarget, FPCGMetadataStringOpTest, "Plugins.PCG.Metadata.StringOp.SplitInvalidOutputTarget", PCGTestsCommon::TestFlags)

bool FPCGMetadataStringOp_SplitInvalidOutputTarget::RunTest(const FString& Parameters)
{
	// An array of strings cannot be written into a point property. Both expected errors must be raised at least once,
	// otherwise the test fails, so these two calls are the assertion.
	AddExpectedErrorPlain(TEXT("is not compatible with operation output type"), EAutomationExpectedErrorFlags::Contains, /*Occurrences=*/0);
	AddExpectedErrorPlain(TEXT("Error while creating output attributes"), EAutomationExpectedErrorFlags::Contains, /*Occurrences=*/0);

	PCGTestsCommon::FTestData TestData;
	UPCGMetadataStringOpSettings* Settings = SetupSplit(TestData, CreateStringPointData({TEXT("a,b,c")}, InputAttributeName), TEXT(","), {});
	Settings->OutputTarget.SetPointProperty(EPCGPointProperties::Density);

	const TUniquePtr<FPCGContext> Context = ExecuteSplit(TestData);

	// The operation was aborted, so nothing wrote an OutResult attribute anywhere.
	for (const FPCGTaggedData& TaggedData : Context->OutputData.TaggedData)
	{
		if (const UPCGData* OutputData = TaggedData.Data; OutputData && OutputData->ConstMetadata())
		{
			UTEST_TRUE("Output attribute was not created", OutputData->ConstMetadata()->GetConstAttribute(OutputAttributeName) == nullptr);
		}
	}

	return true;
}

#endif // WITH_EDITOR
