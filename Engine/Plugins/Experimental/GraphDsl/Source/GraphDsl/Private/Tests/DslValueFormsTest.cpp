// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslValueForms.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslValueFormsSpec, "GraphDsl.Core.ValueForms", GraphDslTest::Flags)
	// Parses exactly one form.
	FDslForm ParseForm(const TCHAR* Source)
	{
		const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(Source);
		if (!TestEqual(TEXT("parsed one form"), Parsed.Num(), 1))
		{
			return FDslForm();
		}
		return Parsed[0];
	}
END_DEFINE_SPEC(FGraphDslValueFormsSpec)

void FGraphDslValueFormsSpec::Define()
{
	Describe(TEXT("StripRefPrefix"), [this]()
	{
		It(TEXT("strips the three prefixes and rejects everything else"), [this]()
		{
			FString Path;
			TestTrue(TEXT("obj:"), Values::StripRefPrefix(TEXT("obj:/Game/A.A"), Path));
			TestEqual(TEXT("obj path"), Path, FString(TEXT("/Game/A.A")));
			TestTrue(TEXT("class:"), Values::StripRefPrefix(TEXT("class:/Script/Engine.Actor"), Path));
			TestEqual(TEXT("class path"), Path, FString(TEXT("/Script/Engine.Actor")));
			TestTrue(TEXT("soft:"), Values::StripRefPrefix(TEXT("soft:/Game/B.B"), Path));
			TestEqual(TEXT("soft path"), Path, FString(TEXT("/Game/B.B")));
			TestFalse(TEXT("bare path"), Values::StripRefPrefix(TEXT("/Game/A.A"), Path));
			TestFalse(TEXT("case-sensitive"), Values::StripRefPrefix(TEXT("Obj:/Game/A.A"), Path));
			TestFalse(TEXT("empty"), Values::StripRefPrefix(TEXT(""), Path));
		});
	});

	Describe(TEXT("IsTupleForm"), [this]()
	{
		It(TEXT("accepts plain lists of two or more numbers only"), [this]()
		{
			TestTrue(TEXT("ints"), Values::IsTupleForm(ParseForm(TEXT("(1 2 3)"))));
			TestTrue(TEXT("mixed numeric kinds"), Values::IsTupleForm(ParseForm(TEXT("(1 2.5)"))));
			TestTrue(TEXT("negative floats"), Values::IsTupleForm(ParseForm(TEXT("(-1.5 0.25 3 4)"))));
			TestFalse(TEXT("single number keeps the call error"), Values::IsTupleForm(ParseForm(TEXT("(5)"))));
			TestFalse(TEXT("a symbol member is an expression"), Values::IsTupleForm(ParseForm(TEXT("(a 2)"))));
			TestFalse(TEXT("a nested list is an expression"), Values::IsTupleForm(ParseForm(TEXT("(1 (2 3))"))));
			TestFalse(TEXT("arrays are arrays, not tuples"), Values::IsTupleForm(ParseForm(TEXT("[1 2 3]"))));
			TestFalse(TEXT("struct form is not a tuple"), Values::IsTupleForm(ParseForm(TEXT("(struct :X 1)"))));
			TestFalse(TEXT("a string member is not numeric"), Values::IsTupleForm(ParseForm(TEXT("(1 \"2\")"))));
			TestFalse(TEXT("a bool member is not numeric"), Values::IsTupleForm(ParseForm(TEXT("(1 true)"))));
		});
	});

	Describe(TEXT("ParseStructPairs"), [this]()
	{
		It(TEXT("destructures fields and skips an informational type tag"), [this]()
		{
			TArray<TPair<FString, const FDslForm*>> Pairs;
			const FDslForm Plain = ParseForm(TEXT("(struct :X 1 :`Name A` \"hi\")"));
			TestTrue(TEXT("is struct form"), Values::IsStructForm(Plain));
			if (TestTrue(TEXT("plain parses"), Values::ParseStructPairs(Plain, Pairs))
				&& TestEqual(TEXT("two pairs"), Pairs.Num(), 2))
			{
				TestEqual(TEXT("first field"), Pairs[0].Key, FString(TEXT("X")));
				TestEqual(TEXT("first value"), Pairs[0].Value->IntValue, (int64)1);
				TestEqual(TEXT("second field is a delimited name"), Pairs[1].Key, FString(TEXT("Name A")));
				TestEqual(TEXT("second value"), Pairs[1].Value->StringValue, FString(TEXT("hi")));
			}
			const FDslForm Tagged = ParseForm(TEXT("(struct FooType :X 1)"));
			if (TestTrue(TEXT("type tag skipped"), Values::ParseStructPairs(Tagged, Pairs))
				&& TestEqual(TEXT("one pair"), Pairs.Num(), 1))
			{
				TestEqual(TEXT("field past the tag"), Pairs[0].Key, FString(TEXT("X")));
			}
			if (TestTrue(TEXT("bare (struct) parses"), Values::ParseStructPairs(ParseForm(TEXT("(struct)")), Pairs)))
			{
				TestEqual(TEXT("bare struct has no pairs"), Pairs.Num(), 0);
			}
		});

		It(TEXT("rejects malformed walks and non-struct heads"), [this]()
		{
			TArray<TPair<FString, const FDslForm*>> Pairs;
			TestFalse(TEXT("key with no value"), Values::ParseStructPairs(ParseForm(TEXT("(struct :X)")), Pairs));
			TestFalse(TEXT("positional where a key belongs"), Values::ParseStructPairs(ParseForm(TEXT("(struct :X 1 2)")), Pairs));
			TestFalse(TEXT("not a struct head"), Values::ParseStructPairs(ParseForm(TEXT("(map :X 1)")), Pairs));
			TestFalse(TEXT("value-form heads are case-sensitive"), Values::IsStructForm(ParseForm(TEXT("(STRUCT :X 1)"))));
			TestFalse(TEXT("a tuple is not a struct form"), Values::ParseStructPairs(ParseForm(TEXT("(1 2 3)")), Pairs));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
