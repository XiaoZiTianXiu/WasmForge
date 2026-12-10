// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslParser.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslFormatterSpec, "GraphDsl.Core.Formatter", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslFormatterSpec)

void FGraphDslFormatterSpec::Define()
{
	Describe(TEXT("Literals"), [this]()
	{
		It(TEXT("formats integer and boolean literals and plain symbols"), [this]()
		{
			TestEqual(TEXT("int 42"), FDslFormatter::FormatInline(FDslForm::MakeInt(42)), FString(TEXT("42")));
			TestEqual(TEXT("int -7"), FDslFormatter::FormatInline(FDslForm::MakeInt(-7)), FString(TEXT("-7")));
			TestEqual(TEXT("bool true"), FDslFormatter::FormatInline(FDslForm::MakeBool(true)), FString(TEXT("true")));
			TestEqual(TEXT("bool false"), FDslFormatter::FormatInline(FDslForm::MakeBool(false)), FString(TEXT("false")));
			TestEqual(TEXT("symbol"), FDslFormatter::FormatInline(FDslForm::MakeSymbol(TEXT("sym"))), FString(TEXT("sym")));
		});

		It(TEXT("formats float literals preserving decimal point for integer-valued floats"), [this]()
		{
			// Integer-valued float keeps a decimal point so it reparses as Float.
			TestEqual(TEXT("1.0"), FDslFormatter::FormatInline(FDslForm::MakeFloat(1.0)), FString(TEXT("1.0")));
			TestEqual(TEXT("3.14"), FDslFormatter::FormatInline(FDslForm::MakeFloat(3.14)), FString(TEXT("3.14")));
			TestEqual(TEXT("0.5"), FDslFormatter::FormatInline(FDslForm::MakeFloat(0.5)), FString(TEXT("0.5")));
			TestEqual(TEXT("-2.5"), FDslFormatter::FormatInline(FDslForm::MakeFloat(-2.5)), FString(TEXT("-2.5")));
		});

		It(TEXT("float round-trip: formatted text reparses to the same double value"), [this]()
		{
			const double Values[] = { 0.1, 1.0 / 3.0, 123456.789, 1e-9, 6.022e23, -0.0001 };
			for (double Value : Values)
			{
				const FString Text = FDslFormatter::FormatInline(FDslForm::MakeFloat(Value));
				const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(Text);
				TestEqual(TEXT("one reparsed form"), Reparsed.Num(), 1);
				if (Reparsed.Num() == 1)
				{
					TestTrue(TEXT("reparsed is Float"), Reparsed[0].Kind == EDslFormKind::Float);
					TestTrue(TEXT("reparsed value matches"), Reparsed[0].FloatValue == Value);
				}
			}
		});

		It(TEXT("escapes quotes and backslashes inside string literals"), [this]()
		{
			const FDslForm Form = FDslForm::MakeString(TEXT("a \"quote\" and \\ slash"));
			TestEqual(TEXT("string escaping"),
				FDslFormatter::FormatInline(Form),
				FString(TEXT("\"a \\\"quote\\\" and \\\\ slash\"")));
		});
	});

	Describe(TEXT("Symbols"), [this]()
	{
		It(TEXT("prints a bare symbol as it stands"), [this]()
		{
			// Grammar words and document-defined bind names remain bare.
			TestEqual(TEXT("plain head"),
				FDslFormatter::FormatInline(FDslForm::MakeSymbol(TEXT("Alpha"))), FString(TEXT("Alpha")));
			TestEqual(TEXT("keyword"),
				FDslFormatter::FormatInline(FDslForm::MakeSymbol(TEXT(":Alpha"))), FString(TEXT(":Alpha")));
			// A balanced-paren operator symbol re-tokenizes as one atom.
			TestEqual(TEXT("Equal(==)"),
				FDslFormatter::FormatInline(FDslForm::MakeSymbol(TEXT("Equal(==)"))), FString(TEXT("Equal(==)")));
		});

		It(TEXT("delimits a keyword name and keeps its prefix outside"), [this]()
		{
			const TArray<FDslForm> Forms = GraphDslTest::ParseOk(TEXT("(set :`Array Element` 5)"));
			const FString Text = FDslFormatter::Format(Forms);
			TestEqual(TEXT("keyword name delimited"), Text, FString(TEXT("(set :`Array Element` 5)\n")));
			TestEqual(TEXT("idempotent"), Text, GraphDslTest::Reformat(Text));
			// A metadata prefix is preserved the same way.
			TestEqual(TEXT("meta prefix"),
				FDslFormatter::FormatInline(FDslForm::MakeExternalName(TEXT(":!Some Meta"))),
				FString(TEXT(":!`Some Meta`")));
		});

		It(TEXT("delimits a name unconditionally, whatever its text"), [this]()
		{
			/** External names use backticks even when their contents could be parsed safely as a bare
			 * symbol or another literal kind. */
			struct { const TCHAR* Name; const TCHAR* Text; } Cases[] = {
				{ TEXT("Alpha"), TEXT("`Alpha`") },
				{ TEXT("My Var"), TEXT("`My Var`") },
				{ TEXT("01"), TEXT("`01`") },
				{ TEXT("true"), TEXT("`true`") },
				{ TEXT("+infinity"), TEXT("`+infinity`") },
				{ TEXT(")"), TEXT("`)`") },
				{ TEXT("[y]"), TEXT("`[y]`") },
				{ TEXT("(("), TEXT("`((`") },
				{ TEXT("Foo(x)y"), TEXT("`Foo(x)y`") },
				{ TEXT("50%"), TEXT("`50%`") },
				{ TEXT("a; b"), TEXT("`a; b`") },
			};
			for (const auto& Case : Cases)
			{
				const FDslForm Name = FDslForm::MakeExternalName(Case.Name);
				TestEqual(*FString::Printf(TEXT("%s delimited"), Case.Name),
					FDslFormatter::FormatInline(Name), FString(Case.Text));

				// Each spelling reparses to the same name, and reformats to the same text.
				const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(FString::Printf(TEXT("(x %s)"), Case.Text));
				if (TestEqual(*FString::Printf(TEXT("%s reparses to one form"), Case.Name), Reparsed.Num(), 1)
					&& TestEqual(TEXT("two items"), Reparsed[0].Items.Num(), 2))
				{
					TestTrue(*FString::Printf(TEXT("%s round-trips"), Case.Name),
						Reparsed[0].Items[1].Equals(Name));
					const FString Once = FDslFormatter::Format(Reparsed);
					TestEqual(TEXT("idempotent"), Once, GraphDslTest::Reformat(Once));
				}
			}
		});

		It(TEXT("escapes a backtick and a backslash inside a name"), [this]()
		{
			const FDslForm Tick = FDslForm::MakeExternalName(TEXT("a`b"));
			const FDslForm Slash = FDslForm::MakeExternalName(TEXT("c\\d"));
			TestEqual(TEXT("backtick escaped"),
				FDslFormatter::FormatInline(Tick), FString(TEXT("`a\\`b`")));
			TestEqual(TEXT("backslash escaped"),
				FDslFormatter::FormatInline(Slash), FString(TEXT("`c\\\\d`")));

			const TArray<FDslForm> Reparsed = GraphDslTest::ParseOk(TEXT("(x `a\\`b` `c\\\\d`)"));
			if (TestEqual(TEXT("one form"), Reparsed.Num(), 1) && TestEqual(TEXT("item count"), Reparsed[0].Items.Num(), 3))
			{
				TestTrue(TEXT("backtick name round-trips"), Reparsed[0].Items[1].Equals(Tick));
				TestTrue(TEXT("backslash name round-trips"), Reparsed[0].Items[2].Equals(Slash));
			}
		});
	});

	Describe(TEXT("Layout"), [this]()
	{
		It(TEXT("formats a short list inline"), [this]()
		{
			TestEqual(TEXT("inline list"),
				GraphDslTest::Reformat(TEXT("(Add :A 1 :B 2)")),
				FString(TEXT("(Add :A 1 :B 2)\n")));
		});

		It(TEXT("formats a document form as a block with inline statements"), [this]()
		{
			/** The top-level form always blocks (each list item is a statement line); the bind
			 * is expression material and renders inline on its line (the structural layout
			 * has no width bound). */
			const FString Expected =
				TEXT("(graph Foo\n")
				TEXT("  (bind x (Node :A 1)))\n");
			TestEqual(TEXT("block list"),
				GraphDslTest::Reformat(TEXT("(graph Foo (bind x (Node :A 1)))")),
				Expected);
		});

		It(TEXT("keeps keyword pairs on a block head line through list values"), [this]()
		{
			/** A top-level form's keyword pairs all belong to the signature, list-valued or
			 * not; the first non-value list item starts the body. */
			const FString Expected =
				TEXT("(top N :a 1 :b (v 2) :c true\n")
				TEXT("  (child (x 1)))\n");
			TestEqual(TEXT("pairs stay on the head line"),
				GraphDslTest::Reformat(TEXT("(top N :a 1 :b (v 2) :c true (child (x 1)))")),
				Expected);
		});

		It(TEXT("gives statement-container bodies a line per statement"), [this]()
		{
			/** if/for/while/switch and keyword-headed continuations stop their head line after
			 * the signature, so body statements hold lines even when inline-renderable. */
			const FString Expected =
				TEXT("(event Foo\n")
				TEXT("  (if (== a b)\n")
				TEXT("    (Print \"hi\")\n")
				TEXT("    (else\n")
				TEXT("      (Print \"lo\"))))\n");
			TestEqual(TEXT("if/else layout"),
				GraphDslTest::Reformat(TEXT("(event Foo (if (== a b) (Print \"hi\") (else (Print \"lo\"))))")),
				Expected);
		});

		It(TEXT("formats an array inline"), [this]()
		{
			TestEqual(TEXT("array inline"),
				GraphDslTest::Reformat(TEXT("(pos [10 20])")),
				FString(TEXT("(pos [10 20])\n")));
		});

		It(TEXT("keeps a metadata pair after a statement signature on its line"), [this]()
		{
			// ':!label _x' extends the signature; the first non-meta item starts the body.
			const FString Expected =
				TEXT("(event Foo\n")
				TEXT("  (if true :!label _x\n")
				TEXT("    (goto _x)))\n");
			TestEqual(TEXT("if with signature metadata"),
				GraphDslTest::Reformat(TEXT("(event Foo (if true :!label _x (goto _x)))")),
				Expected);
		});

		It(TEXT("does not emit InternalNodeId in formatted output"), [this]()
		{
			FDslForm Node = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Node")) });
			Node.InternalNodeId = TEXT("/Game/Foo.Foo:Node_0");
			const FString Text = FDslFormatter::FormatForm(Node);
			TestFalse(TEXT("Node_0 not emitted"), Text.Contains(TEXT("Node_0")));
			TestEqual(TEXT("formatted as plain node"), Text, FString(TEXT("(Node)")));
		});

		It(TEXT("blocks dialect display heads that contain list items"), [this]()
		{
			/** DisplayBlockHeads (FGraphDslDomainInfo) mark nested dialect statement forms whose
			 * bodies read one item per line; a keyword whose list value renders inline stays on
			 * the signature line with its keyword. */
			TSet<FDslName> BlockHeads;
			BlockHeads.Add(FDslName(FString(TEXT("stage"))));
			const FString Source =
				TEXT("(emitter E (stage P :k (v 1) (bind a (B 1)) (bind c (D 2))) (stage Q))");
			auto ParseResult = FDslParser::Parse(Source);
			if (!TestTrue(TEXT("parsed"), ParseResult.HasValue()))
			{
				return;
			}
			const FString Expected =
				TEXT("(emitter E\n")
				TEXT("  (stage P :k (v 1)\n")
				TEXT("    (bind a (B 1))\n")
				TEXT("    (bind c (D 2)))\n")
				TEXT("  (stage Q))\n");
			TestEqual(TEXT("stage blocks; flat stage stays inline"),
				FDslFormatter::Format(ParseResult.GetValue(), &BlockHeads), Expected);
		});

		It(TEXT("leaves dialect display heads inline without the head set"), [this]()
		{
			// Without DisplayBlockHeads, the nested form remains on one line.
			const FString Expected =
				TEXT("(emitter E\n")
				TEXT("  (stage P (bind a (B 1))))\n");
			TestEqual(TEXT("stage stays inline by default"),
				GraphDslTest::Reformat(TEXT("(emitter E (stage P (bind a (B 1))))")),
				Expected);
		});

		It(TEXT("reparses dialect block output to the same forms"), [this]()
		{
			// Block layout is display-only: parse(format(x)) == x, and a second pass is stable.
			TSet<FDslName> BlockHeads;
			BlockHeads.Add(FDslName(FString(TEXT("stage"))));
			const FString Source = TEXT("(emitter E (stage P :n 4 (bind a (B 1))))");
			auto First = FDslParser::Parse(Source);
			if (!TestTrue(TEXT("parsed"), First.HasValue()))
			{
				return;
			}
			const FString Once = FDslFormatter::Format(First.GetValue(), &BlockHeads);
			auto Second = FDslParser::Parse(Once);
			if (!TestTrue(TEXT("reparsed"), Second.HasValue()))
			{
				return;
			}
			TestTrue(TEXT("form trees equal"),
				First.GetValue().Num() == Second.GetValue().Num()
					&& First.GetValue()[0].Equals(Second.GetValue()[0], /*bIgnoreMetaKeywords*/ false));
			TestEqual(TEXT("second pass stable"),
				FDslFormatter::Format(Second.GetValue(), &BlockHeads), Once);
		});
	});

	Describe(TEXT("Comments"), [this]()
	{
		It(TEXT("re-emits leading comments before the form"), [this]()
		{
			const FString Expected =
				TEXT("; header one\n")
				TEXT("; header two\n")
				TEXT("(Node)\n");
			TestEqual(TEXT("leading comments"),
				GraphDslTest::Reformat(TEXT("; header one\n; header two\n(Node)\n")),
				Expected);
		});

		It(TEXT("re-emits color comment tags verbatim"), [this]()
		{
			const FString Expected =
				TEXT(";[1 0 0] red\n")
				TEXT("(Node)\n");
			TestEqual(TEXT("color comment"),
				GraphDslTest::Reformat(TEXT(";[1 0 0] red\n(Node)\n")),
				Expected);
		});

		It(TEXT("renders nested-depth semicolons flush (';;' grammar)"), [this]()
		{
			/** The tokenizer consumes the first semicolon and retains the rest in the payload.
			 * A semicolon-leading payload renders without an added space, preserving nesting depth. */
			const FString Expected =
				TEXT("; outer\n")
				TEXT(";; nested\n")
				TEXT(";;[1 0 0] nested tag\n")
				TEXT("(Node)\n");
			TestEqual(TEXT("nested depth"),
				GraphDslTest::Reformat(TEXT("; outer\n;; nested\n;;[1 0 0] nested tag\n(Node)\n")),
				Expected);
		});

		It(TEXT("normalises whitespace around a trailing comment"), [this]()
		{
			TestEqual(TEXT("trailing comment"),
				GraphDslTest::Reformat(TEXT("(Node)   ;    a note\n")),
				FString(TEXT("(Node) ; a note\n")));
		});

		It(TEXT("drops comments attached inside an inline-rendered array (documented rule)"), [this]()
		{
			/** Arrays render inline, so element comments cannot be represented and are dropped.
			 * The remaining output must still parse and format idempotently. */
			TestEqual(TEXT("array element comment dropped"),
				GraphDslTest::Reformat(TEXT("(Node :!pos [1 ; lost\n 2])")),
				FString(TEXT("(Node :!pos [1 2])\n")));
		});

		It(TEXT("moves parent closing paren to its own line when the last child has a trailing comment"), [this]()
		{
			/** The trailing comment on the last child would swallow the parent's ')' if that ')' shared
			 * its line, breaking reparse. The ')' must move to its own line at the parent's indent.
			 * (The input needs the newline before ')' for the same reason.) */
			const FString Expected =
				TEXT("(outer\n")
				TEXT("  (inner) ; note\n")
				TEXT(")\n");
			TestEqual(TEXT("nested trailing comment"),
				GraphDslTest::Reformat(TEXT("(outer (inner) ; note\n)")),
				Expected);
		});
	});

	Describe(TEXT("Idempotence"), [this]()
	{
		It(TEXT("formatting is stable under a second format pass"), [this]()
		{
			const TCHAR* Corpus[] =
			{
				TEXT("(Add :A 1 :B 2.5)"),
				TEXT("(graph Foo (bind x (Node :A 1)) (bind y (Other :B \"hi\")))"),
				TEXT("; a header\n(event Tick (Print :Text \"hello\"))"),
				TEXT(";[1 0 0] red box\n;[1 0 0] second line\n(Node :Flag true)"),
				TEXT("; outer\n;; nested\n;;[1 0 0] nested tag\n(Node :Flag true)"),
				TEXT("(pos [1 2 3] [4 5 6])"),
				TEXT("(outer (mid (inner :deep 9)))"),
				TEXT("(set :`Array Element` 5)"),
				TEXT("(Node :Name `My Var (x)`)"),
				TEXT("(Op Equal(==) a b)"),
				TEXT("(fn Compute (A B) (bind r (Multiply A B)) (return r))"),
				TEXT("(Node) ; trailing note"),
				TEXT("(list (a) (b) (c))"),
				TEXT("(mix 1 2.0 true \"str\" sym [x y])"),
				TEXT("(x :`)`)"),
				TEXT("(x :`[y]`)"),
				TEXT("(x :`((`)"),
				TEXT("(outer (inner) ; note\n)"),
				TEXT("(a (b (c) ; deep\n))"),
				TEXT("(wrap `01` (child :k v))"),
				TEXT("(x `a\\`b` `c\\\\d`)"),
			};

			for (const TCHAR* Snippet : Corpus)
			{
				/** Guard against ParseOk swallowing a parse error: an empty parse would reformat to ""
				 * and pass idempotence trivially. The first parse must actually produce forms. */
				const TArray<FDslForm> Parsed = GraphDslTest::ParseOk(Snippet);
				TestTrue(
					*FString::Printf(TEXT("snippet produced no forms: %s"), Snippet),
					Parsed.Num() > 0);

				if (Parsed.Num() > 0)
				{
					const FString Once = FDslFormatter::Format(Parsed);
					const FString Twice = GraphDslTest::Reformat(Once);
					TestEqual(
						*FString::Printf(TEXT("idempotence failed for: %s"), Snippet),
						Once,
						Twice);
				}
			}
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
