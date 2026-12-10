// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormArgs.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslFormArgsSpec, "GraphDsl.Core.FormArgs", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslFormArgsSpec)

void FGraphDslFormArgsSpec::Define()
{
	Describe(TEXT("KeywordName"), [this]()
	{
		It(TEXT("drops the colon and keeps the name"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(x :`Key A` :Plain value)"));
			if (!TestEqual(TEXT("parsed"), Parsed.Num(), 1)) { return; }
			TestEqual(TEXT("delimited keyword name"), Forms::KeywordName(Parsed[0].Items[1]), FString(TEXT("Key A")));
			TestEqual(TEXT("plain keyword"), Forms::KeywordName(Parsed[0].Items[2]), FString(TEXT("Plain")));
			TestEqual(TEXT("non-keyword is empty"), Forms::KeywordName(Parsed[0].Items[3]), FString());
			TestEqual(TEXT("head is empty"), Forms::KeywordName(Parsed[0].Items[0]), FString());
		});

		It(TEXT("KeywordBody keeps a meta keyword's bang; MetaName strips it"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(x :Plain :!pos value)"));
			if (!TestEqual(TEXT("parsed"), Parsed.Num(), 1)) { return; }
			TestEqual(TEXT("plain keyword body"), Parsed[0].Items[1].KeywordBody(), FString(TEXT("Plain")));
			TestEqual(TEXT("plain keyword has no meta name"), Parsed[0].Items[1].MetaName(), FString());
			TestEqual(TEXT("meta keyword body keeps '!'"), Parsed[0].Items[2].KeywordBody(), FString(TEXT("!pos")));
			TestEqual(TEXT("meta name drops ':!'"), Parsed[0].Items[2].MetaName(), FString(TEXT("pos")));
			TestEqual(TEXT("non-keyword symbol is empty"), Parsed[0].Items[3].KeywordBody(), FString());
			TestEqual(TEXT("non-keyword symbol has no meta name"), Parsed[0].Items[3].MetaName(), FString());
		});
	});

	Describe(TEXT("NameAndValueText"), [this]()
	{
		It(TEXT("TryNameText takes only symbols and strings"), [this]()
		{
			FString Out;
			TestTrue(TEXT("symbol"), Forms::TryNameText(FDslForm::MakeSymbol(TEXT("My Var")), Out));
			TestEqual(TEXT("symbol payload"), Out, FString(TEXT("My Var")));
			TestTrue(TEXT("string"), Forms::TryNameText(FDslForm::MakeString(TEXT("Quoted Name")), Out));
			TestEqual(TEXT("string payload"), Out, FString(TEXT("Quoted Name")));
			TestFalse(TEXT("bool refused"), Forms::TryNameText(FDslForm::MakeBool(true), Out));
			TestFalse(TEXT("int refused"), Forms::TryNameText(FDslForm::MakeInt(1), Out));
			TestFalse(TEXT("float refused"), Forms::TryNameText(FDslForm::MakeFloat(1.5), Out));
			TestFalse(TEXT("list refused"), Forms::TryNameText(FDslForm::MakeList(), Out));
			TestFalse(TEXT("array refused"), Forms::TryNameText(FDslForm::MakeArray(), Out));
		});

		It(TEXT("TryValueText stringifies atoms in canonical spellings and refuses containers"), [this]()
		{
			FString Out;
			TestTrue(TEXT("symbol"), Forms::TryValueText(FDslForm::MakeSymbol(TEXT("Name")), Out));
			TestEqual(TEXT("symbol payload"), Out, FString(TEXT("Name")));
			TestTrue(TEXT("bool"), Forms::TryValueText(FDslForm::MakeBool(true), Out));
			TestEqual(TEXT("bool spelling"), Out, FString(TEXT("true")));
			TestTrue(TEXT("int"), Forms::TryValueText(FDslForm::MakeInt(-7), Out));
			TestEqual(TEXT("int spelling"), Out, FString(TEXT("-7")));
			TestTrue(TEXT("float"), Forms::TryValueText(FDslForm::MakeFloat(1.5), Out));
			TestEqual(TEXT("float canonical spelling"), Out, FString(TEXT("1.5")));
			TestFalse(TEXT("list refused"), Forms::TryValueText(FDslForm::MakeList(), Out));
		});
	});

	Describe(TEXT("DescribeForm"), [this]()
	{
		It(TEXT("renders plain names, DSL literal spellings, and container brackets"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(
				TEXT("(`My Node` \"a \\\"b\\\"\" true -2 1.5 [1 2] (inner x))"));
			if (!TestEqual(TEXT("parsed"), Parsed.Num(), 1)) { return; }
			/** Symbols render as their plain name without delimiters, strings quoted but unescaped,
			 * lists and arrays in their own brackets. This is error text; it need not be parseable. */
			TestEqualSensitive(TEXT("whole form"), DescribeForm(Parsed[0]),
				FString(TEXT("(My Node \"a \"b\"\" true -2 1.5 [1 2] (inner x))")));
		});

		It(TEXT("truncates past 80 characters with an ellipsis"), [this]()
		{
			const FString Long = FString::ChrN(100, TEXT('x'));
			const FString Rendered = DescribeForm(FDslForm::MakeSymbol(Long));
			TestEqual(TEXT("length capped"), Rendered.Len(), 80);
			TestTrue(TEXT("ends with ellipsis"), Rendered.EndsWith(TEXT("...")));
			TestEqualSensitive(TEXT("prefix kept"), Rendered.Left(77), Long.Left(77));
		});
	});

	Describe(TEXT("SplitArgs"), [this]()
	{
		It(TEXT("splits positionals then keyword pairs"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(Node a 2 :K 1 :J two)"));
			if (!TestEqual(TEXT("parsed"), Parsed.Num(), 1)) { return; }
			TArray<const FDslForm*> Positionals;
			TArray<TPair<FString, const FDslForm*>> Keywords;
			FString Error;
			TestTrue(TEXT("splits"), Forms::SplitArgs(Parsed[0].Items, 1, Positionals, Keywords, Error));
			if (!TestEqual(TEXT("two positionals"), Positionals.Num(), 2)) { return; }
			TestEqual(TEXT("positional 0"), Positionals[0]->StringValue, FString(TEXT("a")));
			TestTrue(TEXT("positional 1 is the int"), Positionals[1]->Kind == EDslFormKind::Int && Positionals[1]->IntValue == 2);
			if (!TestEqual(TEXT("two keyword pairs"), Keywords.Num(), 2)) { return; }
			TestEqual(TEXT("first key"), Keywords[0].Key, FString(TEXT("K")));
			TestTrue(TEXT("first value"), Keywords[0].Value->Kind == EDslFormKind::Int && Keywords[0].Value->IntValue == 1);
			TestEqual(TEXT("second key"), Keywords[1].Key, FString(TEXT("J")));
			TestEqual(TEXT("second value"), Keywords[1].Value->StringValue, FString(TEXT("two")));
		});

		It(TEXT("accepts an empty tail"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(Node)"));
			TArray<const FDslForm*> Positionals;
			TArray<TPair<FString, const FDslForm*>> Keywords;
			FString Error;
			TestTrue(TEXT("splits"), Forms::SplitArgs(Parsed[0].Items, 1, Positionals, Keywords, Error));
			TestEqual(TEXT("no positionals"), Positionals.Num(), 0);
			TestEqual(TEXT("no keywords"), Keywords.Num(), 0);
		});

		It(TEXT("fails a trailing keyword with no value"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(Node a :Flag)"));
			TArray<const FDslForm*> Positionals;
			TArray<TPair<FString, const FDslForm*>> Keywords;
			FString Error;
			TestFalse(TEXT("fails"), Forms::SplitArgs(Parsed[0].Items, 1, Positionals, Keywords, Error));
			TestEqual(TEXT("error names the keyword"), Error, FString(TEXT("keyword ':Flag' has no value")));
		});

		It(TEXT("fails a positional after any keyword"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(Node :K 1 stray)"));
			TArray<const FDslForm*> Positionals;
			TArray<TPair<FString, const FDslForm*>> Keywords;
			FString Error;
			TestFalse(TEXT("fails"), Forms::SplitArgs(Parsed[0].Items, 1, Positionals, Keywords, Error));
			TestEqual(TEXT("error text"), Error, FString(TEXT("expected a :keyword argument")));
		});
	});

	Describe(TEXT("ParseDecl"), [this]()
	{
		It(TEXT("parses name, keyword spec, and valueless flags"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(`P Q` :type Float :default 1.5 :flagA)"));
			if (!TestEqual(TEXT("parsed"), Parsed.Num(), 1)) { return; }
			FString Name;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Parsed[0], Name, Spec, Flags);
			TestEqual(TEXT("declared name"), Name, FString(TEXT("P Q")));
			if (!TestEqual(TEXT("two spec entries"), Spec.Num(), 2)) { return; }
			TestEqual(TEXT(":type value"), Spec.FindChecked(FDslName(TEXT("type")))->StringValue, FString(TEXT("Float")));
			TestTrue(TEXT(":default value"), Spec.FindChecked(FDslName(TEXT("default")))->Kind == EDslFormKind::Float);
			TestTrue(TEXT("flagA is a flag"), Flags.Contains(FDslName(TEXT("flagA"))));
		});

		It(TEXT("treats a keyword followed by a keyword as a flag"), [this]()
		{
			// ':a' pairs only with a non-keyword value; ':a :b 1' makes :a a flag and (:b 1) a pair.
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(N :a :b 1)"));
			FString Name;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Parsed[0], Name, Spec, Flags);
			TestEqual(TEXT("name"), Name, FString(TEXT("N")));
			TestTrue(TEXT("a is a flag"), Flags.Contains(FDslName(TEXT("a"))));
			TestTrue(TEXT("b is a pair"), Spec.Contains(FDslName(TEXT("b"))));
		});

		It(TEXT("ignores stray positional tokens"), [this]()
		{
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(N stray :k 1)"));
			FString Name;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Parsed[0], Name, Spec, Flags);
			TestEqual(TEXT("name"), Name, FString(TEXT("N")));
			TestEqual(TEXT("one spec entry"), Spec.Num(), 1);
			TestEqual(TEXT("no flags"), Flags.Num(), 0);
		});

		It(TEXT("keys declaration keywords case-sensitively"), [this]()
		{
			// Declaration keywords are grammar tokens: ':Type' is a distinct (unknown) key.
			const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(TEXT("(N :Type Float :Advanced)"));
			FString Name;
			TMap<FDslName, const FDslForm*> Spec;
			TSet<FDslName> Flags;
			Forms::ParseDecl(Parsed[0], Name, Spec, Flags);
			TestFalse(TEXT("lowercase :type does not match"), Spec.Contains(FDslName(TEXT("type"))));
			TestTrue(TEXT("the authored spelling is the key"), Spec.Contains(FDslName(TEXT("Type"))));
			TestFalse(TEXT("lowercase :advanced does not match"), Flags.Contains(FDslName(TEXT("advanced"))));
			TestTrue(TEXT("the authored flag spelling is the key"), Flags.Contains(FDslName(TEXT("Advanced"))));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
