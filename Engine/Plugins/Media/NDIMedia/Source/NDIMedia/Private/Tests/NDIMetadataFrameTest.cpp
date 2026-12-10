// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Player/NDIMetadataFrame.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::NDIMedia::Metadata::Tests
{
	/** Returns how many times InNeedle occurs in InHaystack, counting non-overlapping matches. */
	int32 CountOccurrences(const FString& InHaystack, const FString& InNeedle)
	{
		int32 Count = 0;
		int32 Index = InHaystack.Find(InNeedle, ESearchCase::CaseSensitive, ESearchDir::FromStart);

		while (Index != INDEX_NONE)
		{
			++Count;
			Index = InHaystack.Find(InNeedle, ESearchCase::CaseSensitive, ESearchDir::FromStart, Index + InNeedle.Len());
		}

		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMetadataFrameElementTest, "System.Plugins.NDIMedia.MetadataFrame.Element", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIMetadataFrameElementTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Metadata;

	TestEqual(TEXT("Element wraps its data"), BuildElement(TEXT("Tally"), TEXT("OnProgram")), TEXT("<Tally>OnProgram</Tally>"));
	TestEqual(TEXT("Empty data still produces a closed element"), BuildElement(TEXT("Tally"), FString()), TEXT("<Tally></Tally>"));
	TestEqual(TEXT("Element data is escaped"), BuildElement(TEXT("Tally"), TEXT("A & B < C")), TEXT("<Tally>A &amp; B &lt; C</Tally>"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMetadataFrameAttributesTest, "System.Plugins.NDIMedia.MetadataFrame.Attributes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIMetadataFrameAttributesTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Metadata;
	using namespace UE::NDIMedia::Metadata::Tests;

	TestEqual(TEXT("No attributes produces a bare empty element"), BuildElement(TEXT("Tally"), TMap<FString, FString>()), TEXT("<Tally/>"));

	const TMap<FString, FString> SingleAttribute = { { TEXT("on_program"), TEXT("true") } };
	TestEqual(TEXT("A single attribute is emitted once"), BuildElement(TEXT("Tally"), SingleAttribute), TEXT("<Tally on_program=\"true\"/>"));

	// Regression for UE-391761: the loop body was duplicated, so every attribute was appended twice.
	// TMap iteration order is unspecified, so this asserts on occurrence counts rather than on the
	// exact string. Duplicate attribute names within one element violate the XML "Unique Att Spec"
	// well-formedness constraint, which is the defect being guarded against.
	const TMap<FString, FString> ManyAttributes =
	{
		{ TEXT("on_program"), TEXT("true") },
		{ TEXT("on_preview"), TEXT("false") },
		{ TEXT("source"), TEXT("Camera 1") }
	};

	const FString Built = BuildElement(TEXT("Tally"), ManyAttributes);

	for (const TPair<FString, FString>& Attribute : ManyAttributes)
	{
		const FString Expected = TEXT(" ") + Attribute.Key + TEXT("=\"") + Attribute.Value + TEXT("\"");
		TestEqual(*FString::Printf(TEXT("Attribute '%s' is emitted exactly once"), *Attribute.Key), CountOccurrences(Built, Expected), 1);
	}

	TestTrue(TEXT("Element opens correctly"), Built.StartsWith(TEXT("<Tally "), ESearchCase::CaseSensitive));
	TestTrue(TEXT("Element is self closing"), Built.EndsWith(TEXT("/>"), ESearchCase::CaseSensitive));

	// A value carrying a quote used to terminate the attribute early, producing malformed XML by a
	// different route than the duplication above.
	const TMap<FString, FString> AttributeNeedingEscape = { { TEXT("source"), TEXT("Cam \"A\" & B") } };
	TestEqual(TEXT("Attribute values are escaped"), BuildElement(TEXT("Tally"), AttributeNeedingEscape), TEXT("<Tally source=\"Cam &quot;A&quot; &amp; B\"/>"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMetadataFrameEscapeTest, "System.Plugins.NDIMedia.MetadataFrame.Escape", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIMetadataFrameEscapeTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Metadata;

	TestEqual(TEXT("Text without reserved characters is unchanged"), EscapeText(TEXT("Camera 1")), TEXT("Camera 1"));
	TestEqual(TEXT("Empty text is unchanged"), EscapeText(FString()), FString());
	TestEqual(TEXT("All five predefined entities are replaced"), EscapeText(TEXT("&\"'<>")), TEXT("&amp;&quot;&apos;&lt;&gt;"));

	// The ampersand must be replaced before the entities that introduce ampersands of their own,
	// otherwise "<" would become "&amp;lt;".
	TestEqual(TEXT("Ampersands introduced by escaping are not escaped again"), EscapeText(TEXT("<")), TEXT("&lt;"));
	TestEqual(TEXT("A literal ampersand is escaped once"), EscapeText(TEXT("A & B")), TEXT("A &amp; B"));

	// Escaping is not idempotent by design: the input is raw text, so an ampersand that already
	// forms an entity is still a literal ampersand and is escaped.
	TestEqual(TEXT("Pre-escaped text is treated as literal"), EscapeText(TEXT("&amp;")), TEXT("&amp;amp;"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
