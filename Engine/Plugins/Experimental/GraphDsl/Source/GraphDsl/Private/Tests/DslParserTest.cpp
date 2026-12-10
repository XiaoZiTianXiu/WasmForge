// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslParser.h"
#include "Tests/GraphDslTestFixture.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslParserSpec, "GraphDsl.Core.Parser", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslParserSpec)

void FGraphDslParserSpec::Define()
{
	Describe(TEXT("Tokens"), [this]()
	{
		It(TEXT("parses every atom kind in a single list"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(sym \"a string\" 42 -7 3.14 1.0 true false)"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& List = Forms[0];
			TestTrue(TEXT("top-level is a list"), List.Kind == EDslFormKind::List);
			if (!TestEqual(TEXT("list item count"), List.Items.Num(), 8))
			{
				return;
			}

			TestTrue(TEXT("Items[0] is Symbol"), List.Items[0].Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("Items[0] value"), List.Items[0].StringValue, FString(TEXT("sym")));

			TestTrue(TEXT("Items[1] is String"), List.Items[1].Kind == EDslFormKind::String);
			TestEqual(TEXT("Items[1] value"), List.Items[1].StringValue, FString(TEXT("a string")));

			TestTrue(TEXT("Items[2] is Int"), List.Items[2].Kind == EDslFormKind::Int);
			TestTrue(TEXT("Items[2] value == 42"), List.Items[2].IntValue == 42);

			TestTrue(TEXT("Items[3] is Int"), List.Items[3].Kind == EDslFormKind::Int);
			TestTrue(TEXT("Items[3] value == -7"), List.Items[3].IntValue == -7);

			TestTrue(TEXT("Items[4] is Float"), List.Items[4].Kind == EDslFormKind::Float);
			TestTrue(TEXT("Items[4] value near 3.14"), FMath::Abs(List.Items[4].FloatValue - 3.14) < 1e-9);

			// "1.0" must stay a Float, not collapse to Int.
			TestTrue(TEXT("Items[5] is Float"), List.Items[5].Kind == EDslFormKind::Float);
			TestTrue(TEXT("Items[5] value near 1.0"), FMath::Abs(List.Items[5].FloatValue - 1.0) < 1e-12);

			TestTrue(TEXT("Items[6] is Bool"), List.Items[6].Kind == EDslFormKind::Bool);
			TestTrue(TEXT("Items[6] is true"), List.Items[6].bBoolValue);
			TestTrue(TEXT("Items[7] is Bool"), List.Items[7].Kind == EDslFormKind::Bool);
			TestFalse(TEXT("Items[7] is false"), List.Items[7].bBoolValue);
		});

		It(TEXT("parses string escape sequences"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("\"a \\\"quote\\\" and \\\\ slash\""));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("is String"), Forms[0].Kind == EDslFormKind::String);
			TestEqual(TEXT("decoded value"), Forms[0].StringValue, FString(TEXT("a \"quote\" and \\ slash")));
		});

		It(TEXT("parses nested lists"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(outer (inner 1) (inner 2))"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& Outer = Forms[0];
			if (!TestEqual(TEXT("outer item count"), Outer.Items.Num(), 3))
			{
				return;
			}
			TestTrue(TEXT("Items[1] is List"), Outer.Items[1].Kind == EDslFormKind::List);
			TestTrue(TEXT("Items[2] is List"), Outer.Items[2].Kind == EDslFormKind::List);
			TestEqual(TEXT("inner head"), Outer.Items[1].Head(), FString(TEXT("inner")));
		});

		It(TEXT("parses arrays including nested arrays and lists"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("[1 2 [3 4] (x)]"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& Arr = Forms[0];
			TestTrue(TEXT("is Array"), Arr.Kind == EDslFormKind::Array);
			if (!TestEqual(TEXT("item count"), Arr.Items.Num(), 4))
			{
				return;
			}
			TestTrue(TEXT("Items[2] is Array"), Arr.Items[2].Kind == EDslFormKind::Array);
			TestTrue(TEXT("Items[3] is List"), Arr.Items[3].Kind == EDslFormKind::List);
		});

		It(TEXT("treats a balanced-paren operator as a single symbol token"), [this]()
		{
			// Equal(==) is a single symbol token, not a nested list.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(Equal(==) a b)"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& List = Forms[0];
			if (!TestEqual(TEXT("item count"), List.Items.Num(), 3))
			{
				return;
			}
			TestTrue(TEXT("Items[0] is Symbol"), List.Items[0].Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("Items[0] value"), List.Items[0].StringValue, FString(TEXT("Equal(==)")));
		});

		It(TEXT("parses delimited names as single symbols and marks them"), [this]()
		{
			/** Backticks delimit a name, in a value slot and after a keyword's ':' alike. The name
			 * keeps its spaces, and bExternalName records that it was written as a name. */
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(Node `My Var` :`Spline Sampler` 1)"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1) || !TestEqual(TEXT("item count"), Forms[0].Items.Num(), 4))
			{
				return;
			}
			TestTrue(TEXT("head is a plain symbol"), Forms[0].Items[0].Kind == EDslFormKind::Symbol);
			TestFalse(TEXT("a bare symbol is not a name"), Forms[0].Items[0].bExternalName);

			TestTrue(TEXT("Items[1] is Symbol"), Forms[0].Items[1].Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("Items[1] name"), Forms[0].Items[1].StringValue, FString(TEXT("My Var")));
			TestTrue(TEXT("Items[1] is a name"), Forms[0].Items[1].bExternalName);

			TestTrue(TEXT("Items[2] is a keyword"), Forms[0].Items[2].IsKeyword());
			TestEqual(TEXT("Items[2] payload"), Forms[0].Items[2].StringValue, FString(TEXT(":Spline Sampler")));
			TestTrue(TEXT("Items[2] is a name"), Forms[0].Items[2].bExternalName);
		});

		It(TEXT("decodes escaped backticks and backslashes inside a name"), [this]()
		{
			// Within the delimiters only '\`' and '\\' are escapes.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(x `a\\`b` `c\\\\d`)"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1) || !TestEqual(TEXT("item count"), Forms[0].Items.Num(), 3))
			{
				return;
			}
			TestEqual(TEXT("escaped backtick"), Forms[0].Items[1].StringValue, FString(TEXT("a`b")));
			TestEqual(TEXT("escaped backslash"), Forms[0].Items[2].StringValue, FString(TEXT("c\\d")));
		});

		It(TEXT("keeps a delimited name a symbol even when its text reads as a literal"), [this]()
		{
			// Atom classification applies to bare atoms only, so `01` and `true` stay names.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(x `01` `true`)"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1) || !TestEqual(TEXT("item count"), Forms[0].Items.Num(), 3))
			{
				return;
			}
			TestTrue(TEXT("`01` is a Symbol"), Forms[0].Items[1].Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("`01` name"), Forms[0].Items[1].StringValue, FString(TEXT("01")));
			TestTrue(TEXT("`true` is a Symbol"), Forms[0].Items[2].Kind == EDslFormKind::Symbol);
			TestEqual(TEXT("`true` name"), Forms[0].Items[2].StringValue, FString(TEXT("true")));
		});
	});

	Describe(TEXT("Names"), [this]()
	{
		It(TEXT("keyword helpers distinguish plain and meta keywords and look up values"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(Node :A 1 :!pos [10 20] :B 2)"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& List = Forms[0];

			TestTrue(TEXT("Items[1] is keyword"), List.Items[1].IsKeyword());
			TestFalse(TEXT("Items[1] is not meta-keyword"), List.Items[1].IsMetaKeyword());
			TestTrue(TEXT("Items[3] is meta-keyword"), List.Items[3].IsMetaKeyword());

			const FDslForm* ValueA = List.FindKeywordValue(TEXT(":A"));
			if (TestNotNull(TEXT(":A found"), ValueA))
			{
				TestTrue(TEXT(":A value == 1"), ValueA->IntValue == 1);
			}

			const FDslForm* Pos = List.FindKeywordValue(TEXT(":!pos"));
			if (TestNotNull(TEXT(":!pos found"), Pos))
			{
				TestTrue(TEXT(":!pos is Array"), Pos->Kind == EDslFormKind::Array);
			}

			const FDslForm* Missing = List.FindKeywordValue(TEXT(":Z"));
			TestNull(TEXT(":Z not found"), Missing);
		});

		It(TEXT("Equals ignores meta-keywords and comments when requested"), [this]()
		{
			const TArray<FDslForm> Left = GraphDslTest::ParseOk(TEXT("(Node :A 1 :!pos [0 0])"));
			const TArray<FDslForm> Right = GraphDslTest::ParseOk(TEXT("; leading\n(Node :A 1 :!pos [99 99]) ; trailing"));
			if (!TestEqual(TEXT("left has one form"), Left.Num(), 1) ||
				!TestEqual(TEXT("right has one form"), Right.Num(), 1))
			{
				return;
			}
			TestFalse(TEXT("Equals(ignoresMeta=false) differs"), Left[0].Equals(Right[0], /*bIgnoreMetaKeywords=*/false));
			TestTrue(TEXT("Equals(ignoresMeta=true) matches"), Left[0].Equals(Right[0], /*bIgnoreMetaKeywords=*/true));
		});

		It(TEXT("a symbol carries a graph-owned name apart from a bare one of the same text"), [this]()
		{
			/** A bare symbol and an external name with the same text are different forms because only
			 * the external name requests graph lookup. */
			TestFalse(TEXT("bare differs from name"),
				FDslForm::MakeSymbol(TEXT("A")).Equals(FDslForm::MakeExternalName(TEXT("A"))));
			TestFalse(TEXT("name differs from bare"),
				FDslForm::MakeExternalName(TEXT("A")).Equals(FDslForm::MakeSymbol(TEXT("A"))));
			TestTrue(TEXT("two names of one text match"),
				FDslForm::MakeExternalName(TEXT("A")).Equals(FDslForm::MakeExternalName(TEXT("A"))));

			// The same holds nested, where only one item inside two otherwise equal lists differs.
			const FDslForm Bare = FDslForm::MakeList(
				{ FDslForm::MakeSymbol(TEXT("Node")), FDslForm::MakeSymbol(TEXT(":k")), FDslForm::MakeSymbol(TEXT("A")) });
			const FDslForm Named = FDslForm::MakeList(
				{ FDslForm::MakeSymbol(TEXT("Node")), FDslForm::MakeSymbol(TEXT(":k")), FDslForm::MakeExternalName(TEXT("A")) });
			TestFalse(TEXT("lists differ"), Bare.Equals(Named));
			TestFalse(TEXT("lists differ ignoring metadata too"), Bare.Equals(Named, /*bIgnoreMetaKeywords*/ true));

			// Parsed text agrees with the constructors on both sides.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(Node :k A)\n(Node :k `A`)"));
			if (TestEqual(TEXT("two forms"), Forms.Num(), 2))
			{
				TestTrue(TEXT("bare text matches the bare form"), Forms[0].Equals(Bare));
				TestTrue(TEXT("delimited text matches the named form"), Forms[1].Equals(Named));
				TestFalse(TEXT("the two documents differ"), Forms[0].Equals(Forms[1]));
			}
		});
	});

	Describe(TEXT("Comments"), [this]()
	{
		It(TEXT("attaches own-line comment group to the following form"), [this]()
		{
			const TCHAR* Source =
				TEXT("; first line\n")
				TEXT("; second line\n")
				TEXT("(Node)\n");
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Source);
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			if (!TestEqual(TEXT("two leading comment lines"), Forms[0].LeadingCommentLines.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("first comment"), Forms[0].LeadingCommentLines[0], FString(TEXT("first line")));
			TestEqual(TEXT("second comment"), Forms[0].LeadingCommentLines[1], FString(TEXT("second line")));
		});

		It(TEXT("retains color tag verbatim in a leading comment"), [this]()
		{
			const TCHAR* Source =
				TEXT(";[1 0 0] red header\n")
				TEXT("(Node)\n");
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Source);
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			if (!TestEqual(TEXT("one leading comment"), Forms[0].LeadingCommentLines.Num(), 1))
			{
				return;
			}
			// The color tag is retained verbatim in the first comment line.
			TestEqual(TEXT("color comment"), Forms[0].LeadingCommentLines[0], FString(TEXT("[1 0 0] red header")));
		});

		It(TEXT("attaches a trailing comment to the form on that line"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(Node) ; a trailing note\n(Other)\n"));
			if (!TestEqual(TEXT("two forms"), Forms.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("trailing comment on first"), Forms[0].TrailingComment, FString(TEXT("a trailing note")));
			TestTrue(TEXT("second has no trailing comment"), Forms[1].TrailingComment.IsEmpty());
		});

		It(TEXT("binds trailing comment to the innermost form that closes on that line"), [this]()
		{
			// Two forms close on the same line; the trailing note binds to the inner (last) one.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(outer (inner) ; note\n)\n"));
			if (!TestEqual(TEXT("one top-level form"), Forms.Num(), 1))
			{
				return;
			}
			const FDslForm& Outer = Forms[0];
			if (!TestEqual(TEXT("two items"), Outer.Items.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("inner trailing comment"), Outer.Items[1].TrailingComment, FString(TEXT("note")));
			TestTrue(TEXT("outer has no trailing comment"), Outer.TrailingComment.IsEmpty());
		});

		It(TEXT("reports dangling comment groups through the channel"), [this]()
		{
			/** One group sits before a closer, one at the end of the document: both are
			 * dropped from the tree and reported; the attached group is not reported. */
			const TCHAR* Source =
				TEXT("(outer\n")
				TEXT("  ; attached to inner\n")
				TEXT("  (inner)\n")
				TEXT("  ; before the closer\n")
				TEXT("  ; second line\n")
				TEXT(")\n")
				TEXT("; at end of document\n");
			TArray<FDslDanglingComment> Dangling;
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(Source, &Dangling);
			if (!TestTrue(TEXT("parses"), Result.HasValue()))
			{
				return;
			}
			TestEqual(TEXT("inner keeps its group"),
				Result.GetValue()[0].Items[1].LeadingCommentLines.Num(), 1);
			if (!TestEqual(TEXT("two dangling groups"), Dangling.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("closer group line"), Dangling[0].Line, 4);
			if (TestEqual(TEXT("closer group lines"), Dangling[0].Lines.Num(), 2))
			{
				TestEqual(TEXT("closer group first text"), Dangling[0].Lines[0], FString(TEXT("before the closer")));
				TestEqual(TEXT("closer group second text"), Dangling[0].Lines[1], FString(TEXT("second line")));
			}
			TestEqual(TEXT("document-end group line"), Dangling[1].Line, 7);
			if (TestEqual(TEXT("document-end group lines"), Dangling[1].Lines.Num(), 1))
			{
				TestEqual(TEXT("document-end text"), Dangling[1].Lines[0], FString(TEXT("at end of document")));
			}
		});

		It(TEXT("reports no dangling comments when every group attaches"), [this]()
		{
			TArray<FDslDanglingComment> Dangling;
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(
				TEXT("; header\n(Node) ; trailing\n"), &Dangling);
			TestTrue(TEXT("parses"), Result.HasValue());
			TestEqual(TEXT("no dangling groups"), Dangling.Num(), 0);
		});
	});

	Describe(TEXT("Positions"), [this]()
	{
		It(TEXT("records line and column for each top-level form"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(a)\n  (b)\n"));
			if (!TestEqual(TEXT("two forms"), Forms.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("Forms[0].Line"), Forms[0].Line, 1);
			TestEqual(TEXT("Forms[0].Column"), Forms[0].Column, 1);
			TestEqual(TEXT("Forms[1].Line"), Forms[1].Line, 2);
			TestEqual(TEXT("Forms[1].Column"), Forms[1].Column, 3);
		});
	});

	Describe(TEXT("Errors"), [this]()
	{
		It(TEXT("reports an unterminated string with line and column"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a \"unterminated"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestEqual(TEXT("error line"), Error.Line, 1);
			TestEqual(TEXT("error column"), Error.Column, 4);
			TestTrue(TEXT("message contains 'unterminated string'"), Error.Message.Contains(TEXT("unterminated string")));
		});

		It(TEXT("reports an unterminated string on line two with correct position"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a)\n(b \"oops"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestEqual(TEXT("error line"), Error.Line, 2);
			TestEqual(TEXT("error column"), Error.Column, 4);
		});

		It(TEXT("reports an unterminated name at its opening backtick"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a `Array Element"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestEqual(TEXT("error line"), Error.Line, 1);
			TestEqual(TEXT("error column"), Error.Column, 4);
			TestTrue(TEXT("message names the unterminated name"),
				Error.Message.Contains(TEXT("unterminated backtick-delimited name")));
		});

		It(TEXT("reports an unterminated keyword name at its opening backtick"), [this]()
		{
			// The ':' prefix sits outside the delimiters, so the error points past it.
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a :`Array Element"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestEqual(TEXT("error line"), Error.Line, 1);
			TestEqual(TEXT("error column"), Error.Column, 5);
			TestTrue(TEXT("message names the unterminated name"),
				Error.Message.Contains(TEXT("unterminated backtick-delimited name")));
		});

		It(TEXT("reports an unclosed list pointing at the opening paren"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a (b c)"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestTrue(TEXT("message contains 'Unclosed parenthesis'"), Error.Message.Contains(TEXT("Unclosed parenthesis")));
			// Points at the still-open outer '(' on line 1, column 1.
			TestEqual(TEXT("error line"), Error.Line, 1);
			TestEqual(TEXT("error column"), Error.Column, 1);
		});

		It(TEXT("reports an unclosed array"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("[1 2 3"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			TestTrue(TEXT("message contains 'Unclosed bracket'"), Result.GetError().Message.Contains(TEXT("Unclosed bracket")));
		});

		It(TEXT("rejects nesting deep enough to risk a stack overflow instead of recursing unbounded"), [this]()
		{
			// A well-formed but pathologically deep tree; well under any real graph's depth.
			FString Source;
			for (int32 Index = 0; Index < 10000; ++Index) { Source += TEXT("("); }
			Source += TEXT("a");
			for (int32 Index = 0; Index < 10000; ++Index) { Source += TEXT(")"); }
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(Source);
			TestTrue(TEXT("has error"), Result.HasError());
			if (Result.HasError())
			{
				TestTrue(TEXT("message names the depth limit"), Result.GetError().Message.Contains(TEXT("Nesting too deep")));
			}
		});

		It(TEXT("accepts nesting well inside the depth limit"), [this]()
		{
			FString Source;
			for (int32 Index = 0; Index < 100; ++Index) { Source += TEXT("("); }
			Source += TEXT("a");
			for (int32 Index = 0; Index < 100; ++Index) { Source += TEXT(")"); }
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(Source);
			TestFalse(TEXT("no error"), Result.HasError());
		});

		It(TEXT("reports a stray close-paren with position"), [this]()
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result =
				FDslParser::Parse(TEXT("(a) )"));
			TestTrue(TEXT("has error"), Result.HasError());
			if (!Result.HasError())
			{
				return;
			}
			const FDslParseError Error = Result.GetError();
			TestTrue(TEXT("message contains 'Unexpected )'"), Error.Message.Contains(TEXT("Unexpected )")));
			TestEqual(TEXT("error line"), Error.Line, 1);
			TestEqual(TEXT("error column"), Error.Column, 5);
		});
	});

	Describe(TEXT("IntegerRange"), [this]()
	{
		It(TEXT("parses INT64_MIN exactly"), [this]()
		{
			// -9223372036854775808 is INT64_MIN and must parse exactly (magnitude 2^63 for a negative).
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("-9223372036854775808"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("is Int"), Forms[0].Kind == EDslFormKind::Int);
			TestTrue(TEXT("value is INT64_MIN"), Forms[0].IntValue == std::numeric_limits<int64>::min());
		});

		It(TEXT("parses INT64_MAX exactly"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("9223372036854775807"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("is Int"), Forms[0].Kind == EDslFormKind::Int);
			TestTrue(TEXT("value is INT64_MAX"), Forms[0].IntValue == std::numeric_limits<int64>::max());
		});

		It(TEXT("classifies a positive overflow of int64 as Float"), [this]()
		{
			// 2^63 as a positive value cannot be an int64, so it is classified as a Float, not saturated.
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("9223372036854775808"));
			if (!TestEqual(TEXT("one form"), Forms.Num(), 1))
			{
				return;
			}
			TestTrue(TEXT("is Float"), Forms[0].Kind == EDslFormKind::Float);
		});
	});

	Describe(TEXT("FloatGrammar"), [this]()
	{
		It(TEXT("treats incomplete exponent forms as symbols"), [this]()
		{
			// Without exponent digits, "1e", "1e+", and "1.e" are symbols rather than floats.
			for (const TCHAR* Text : { TEXT("1e"), TEXT("1e+"), TEXT("1.e") })
			{
				const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Text);
				TestEqual(TEXT("one form"), Forms.Num(), 1);
				if (Forms.Num() == 1)
				{
					TestTrue(TEXT("is Symbol"), Forms[0].Kind == EDslFormKind::Symbol);
					TestEqual(TEXT("symbol value"), Forms[0].StringValue, FString(Text));
				}
			}
		});

		It(TEXT("parses valid float forms including bare-decimal and leading-dot"), [this]()
		{
			// The float grammar accepts "1.", ".5", and "1.e5".
			for (const TCHAR* Text : { TEXT("1."), TEXT(".5"), TEXT("1.e5") })
			{
				const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Text);
				TestEqual(TEXT("one form"), Forms.Num(), 1);
				if (Forms.Num() == 1)
				{
					TestTrue(TEXT("is Float"), Forms[0].Kind == EDslFormKind::Float);
				}
			}
		});

		It(TEXT("rejects leading, trailing, and doubled underscores in numeric literals"), [this]()
		{
			// Leading, trailing, and doubled underscores are rejected: these stay symbols.
			for (const TCHAR* Text : { TEXT("_1"), TEXT("1_"), TEXT("1__0") })
			{
				const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Text);
				TestEqual(TEXT("one form"), Forms.Num(), 1);
				if (Forms.Num() == 1)
				{
					TestTrue(TEXT("is Symbol"), Forms[0].Kind == EDslFormKind::Symbol);
					TestEqual(TEXT("symbol value"), Forms[0].StringValue, FString(Text));
				}
			}
			// A single underscore between digits is valid digit grouping.
			const TArray<FDslForm> Grouped = GraphDslTest::ParseOk(TEXT("1_000"));
			if (TestEqual(TEXT("one form"), Grouped.Num(), 1))
			{
				TestTrue(TEXT("is Int"), Grouped[0].Kind == EDslFormKind::Int);
				TestTrue(TEXT("value == 1000"), Grouped[0].IntValue == 1000);
			}
		});

		It(TEXT("NaN float is reflexively equal to itself"), [this]()
		{
			// A NaN float must equal itself; without the NaN special-case Equals would be non-reflexive.
			const FDslForm Nan = FDslForm::MakeFloat(std::numeric_limits<double>::quiet_NaN());
			TestTrue(TEXT("NaN.Equals(NaN)"), Nan.Equals(Nan));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
