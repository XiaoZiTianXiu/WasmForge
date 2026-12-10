// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "PixelStreaming2Utils.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	namespace PS2UtilsTest
	{
		static TSharedPtr<FJsonObject> ParseJson(const FString& In)
		{
			TSharedPtr<FJsonObject>	   Object;
			TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(In);
			FJsonSerializer::Deserialize(Reader, Object);
			return Object;
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtendJsonWithFieldEmpty, "System.Plugins.PixelStreaming2.FPS2ExtendJsonWithFieldEmpty", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtendJsonWithFieldEmpty::RunTest(const FString& Parameters)
	{
		FString OutDesc;
		bool	bSuccess = false;
		ExtendJsonWithField(FString(), TEXT("foo"), TEXT("bar"), OutDesc, bSuccess);

		TestTrue(TEXT("ExtendJsonWithField succeeded on empty descriptor"), bSuccess);
		TSharedPtr<FJsonObject> Parsed = PS2UtilsTest::ParseJson(OutDesc);
		TestTrue(TEXT("Output descriptor is valid JSON"), Parsed.IsValid());
		if (Parsed.IsValid())
		{
			FString FooValue;
			TestTrue(TEXT("Output contains 'foo' field"), Parsed->TryGetStringField(TEXT("foo"), FooValue));
			TestEqual(TEXT("'foo' field equals 'bar'"), FooValue, FString(TEXT("bar")));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtendJsonWithFieldExisting, "System.Plugins.PixelStreaming2.FPS2ExtendJsonWithFieldExisting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtendJsonWithFieldExisting::RunTest(const FString& Parameters)
	{
		FString OutDesc;
		bool	bSuccess = false;
		ExtendJsonWithField(TEXT("{\"a\":\"1\"}"), TEXT("b"), TEXT("2"), OutDesc, bSuccess);

		TestTrue(TEXT("ExtendJsonWithField succeeded on existing descriptor"), bSuccess);
		TSharedPtr<FJsonObject> Parsed = PS2UtilsTest::ParseJson(OutDesc);
		TestTrue(TEXT("Output descriptor is valid JSON"), Parsed.IsValid());
		if (Parsed.IsValid())
		{
			FString A;
			FString B;
			TestTrue(TEXT("Existing 'a' field preserved"), Parsed->TryGetStringField(TEXT("a"), A));
			TestEqual(TEXT("'a' value preserved"), A, FString(TEXT("1")));
			TestTrue(TEXT("New 'b' field added"), Parsed->TryGetStringField(TEXT("b"), B));
			TestEqual(TEXT("'b' value matches"), B, FString(TEXT("2")));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtendJsonWithFieldInvalidDescriptor, "System.Plugins.PixelStreaming2.FPS2ExtendJsonWithFieldInvalidDescriptor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtendJsonWithFieldInvalidDescriptor::RunTest(const FString& Parameters)
	{
		FString OutDesc = TEXT("sentinel");
		bool	bSuccess = true;
		ExtendJsonWithField(TEXT("{not json"), TEXT("foo"), TEXT("bar"), OutDesc, bSuccess);

		TestFalse(TEXT("Malformed descriptor sets OutSuccess to false"), bSuccess);
		TestEqual(TEXT("OutNewDescriptor untouched on failure"), OutDesc, FString(TEXT("sentinel")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtractJsonFromDescriptorSimple, "System.Plugins.PixelStreaming2.FPS2ExtractJsonFromDescriptorSimple", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtractJsonFromDescriptorSimple::RunTest(const FString& Parameters)
	{
		FString OutValue;
		bool	bSuccess = false;
		ExtractJsonFromDescriptor(TEXT("{\"foo\":\"bar\"}"), TEXT("foo"), OutValue, bSuccess);

		TestTrue(TEXT("Simple extract succeeded"), bSuccess);
		TestEqual(TEXT("Extracted value is 'bar'"), OutValue, FString(TEXT("bar")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtractJsonFromDescriptorNested, "System.Plugins.PixelStreaming2.FPS2ExtractJsonFromDescriptorNested", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtractJsonFromDescriptorNested::RunTest(const FString& Parameters)
	{
		FString OutValue;
		bool	bSuccess = false;
		ExtractJsonFromDescriptor(TEXT("{\"Encoder\":{\"MinQP\":\"5\"}}"), TEXT("Encoder.MinQP"), OutValue, bSuccess);

		TestTrue(TEXT("Nested extract succeeded"), bSuccess);
		TestEqual(TEXT("Extracted nested value is '5'"), OutValue, FString(TEXT("5")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtractJsonFromDescriptorLiteralDottedKey, "System.Plugins.PixelStreaming2.FPS2ExtractJsonFromDescriptorLiteralDottedKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtractJsonFromDescriptorLiteralDottedKey::RunTest(const FString& Parameters)
	{
		FString OutValue;
		bool	bSuccess = false;
		ExtractJsonFromDescriptor(TEXT("{\"Encoder.MinQP\":\"5\"}"), TEXT("Encoder.MinQP"), OutValue, bSuccess);

		TestTrue(TEXT("Literal-dotted key extract succeeded via fallback"), bSuccess);
		TestEqual(TEXT("Extracted dotted-key value is '5'"), OutValue, FString(TEXT("5")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtractJsonFromDescriptorMissingKey, "System.Plugins.PixelStreaming2.FPS2ExtractJsonFromDescriptorMissingKey", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtractJsonFromDescriptorMissingKey::RunTest(const FString& Parameters)
	{
		FString OutValue;
		bool	bSuccess = true;
		ExtractJsonFromDescriptor(TEXT("{\"foo\":\"bar\"}"), TEXT("missing"), OutValue, bSuccess);

		TestFalse(TEXT("Missing key sets OutSuccess to false"), bSuccess);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ExtractJsonFromDescriptorMalformed, "System.Plugins.PixelStreaming2.FPS2ExtractJsonFromDescriptorMalformed", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ExtractJsonFromDescriptorMalformed::RunTest(const FString& Parameters)
	{
		FString OutValue;
		bool	bSuccess = true;
		ExtractJsonFromDescriptor(TEXT("{not json"), TEXT("foo"), OutValue, bSuccess);

		TestFalse(TEXT("Malformed JSON sets OutSuccess to false"), bSuccess);

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
