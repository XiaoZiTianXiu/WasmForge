// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslAtomClassify.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslAtomClassifySpec, "GraphDsl.Core.AtomClassify", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslAtomClassifySpec)

void FGraphDslAtomClassifySpec::Define()
{
	Describe(TEXT("IsSafeBareAtom"), [this]()
	{
		It(TEXT("accepts text that tokenizes as one symbol"), [this]()
		{
			for (const TCHAR* Text : {
				TEXT("Alpha"),
				TEXT("My_Var"),
				TEXT("Development|PrintString"),
				TEXT("/Script/Engine.Actor"),
				TEXT("Node.Out"),
				TEXT("50%"),
				TEXT("in-out"),
				TEXT("v2") })
			{
				TestTrue(*FString::Printf(TEXT("%s is safe"), Text), Atoms::IsSafeBareAtom(Text));
			}
		});

		It(TEXT("rejects a leading colon, which would read as a keyword"), [this]()
		{
			TestFalse(TEXT(":Alpha"), Atoms::IsSafeBareAtom(TEXT(":Alpha")));
			TestFalse(TEXT(":!pos"), Atoms::IsSafeBareAtom(TEXT(":!pos")));
			TestFalse(TEXT("a lone colon"), Atoms::IsSafeBareAtom(TEXT(":")));
			// A colon anywhere else is an ordinary character.
			TestTrue(TEXT("class:/Script/Engine.Actor"), Atoms::IsSafeBareAtom(TEXT("class:/Script/Engine.Actor")));
		});

		It(TEXT("rejects empty text and every character that ends or opens an atom"), [this]()
		{
			TestFalse(TEXT("empty"), Atoms::IsSafeBareAtom(FString()));
			struct { const TCHAR* Text; const TCHAR* What; } Cases[] = {
				{ TEXT("My Var"), TEXT("space") },
				{ TEXT("My\tVar"), TEXT("tab") },
				{ TEXT("My\nVar"), TEXT("newline") },
				{ TEXT("My\rVar"), TEXT("carriage return") },
				{ TEXT("a;b"), TEXT("semicolon") },
				{ TEXT("a\"b"), TEXT("double quote") },
				{ TEXT("a`b"), TEXT("backtick") },
				{ TEXT("Foo(x"), TEXT("open paren") },
				{ TEXT("Foo)x"), TEXT("close paren") },
				{ TEXT("Foo[x"), TEXT("open bracket") },
				{ TEXT("Foo]x"), TEXT("close bracket") },
				// Even balanced parentheses are unsafe in arbitrary external text.
				{ TEXT("Equal(==)"), TEXT("balanced parens") },
			};
			for (const auto& Case : Cases)
			{
				TestFalse(*FString::Printf(TEXT("%s is unsafe"), Case.What), Atoms::IsSafeBareAtom(Case.Text));
			}
		});

		It(TEXT("rejects text that tokenizes as a literal of another kind"), [this]()
		{
			for (const TCHAR* Text : {
				TEXT("true"),
				TEXT("FALSE"),
				TEXT("0"),
				TEXT("42"),
				TEXT("-7"),
				TEXT("1_000"),
				TEXT("3.14"),
				TEXT("1e5"),
				TEXT(".5"),
				TEXT("inf"),
				TEXT("+Infinity"),
				TEXT("nan") })
			{
				TestFalse(*FString::Printf(TEXT("%s is unsafe"), Text), Atoms::IsSafeBareAtom(Text));
			}
			// A sign or dot that no digits follow is not a number, so it stands as a symbol.
			TestTrue(TEXT("a lone minus"), Atoms::IsSafeBareAtom(TEXT("-")));
			TestTrue(TEXT("a lone dot"), Atoms::IsSafeBareAtom(TEXT(".")));
			TestTrue(TEXT("1e without digits"), Atoms::IsSafeBareAtom(TEXT("1e")));
			TestTrue(TEXT("a digit-led word"), Atoms::IsSafeBareAtom(TEXT("2Fast")));
		});

		It(TEXT("agrees with the tokenizer on every accepted atom"), [this]()
		{
			/** Accepted text must parse as exactly one Symbol with identical contents. Callers render
			 * rejected text as a string literal instead. */
			for (const TCHAR* Text : {
				TEXT("Alpha"),
				TEXT("Development|PrintString"),
				TEXT("Node.Out"),
				TEXT("50%"),
				TEXT("-"),
				TEXT("1e"),
				TEXT("2Fast"),
				TEXT("class:/Script/Engine.Actor") })
			{
				if (!TestTrue(*FString::Printf(TEXT("%s is safe"), Text), Atoms::IsSafeBareAtom(Text)))
				{
					continue;
				}
				const TArray<FDslForm> Forms = GraphDslTest::ParseOk(Text);
				if (TestEqual(*FString::Printf(TEXT("%s parses to one form"), Text), Forms.Num(), 1))
				{
					TestTrue(*FString::Printf(TEXT("%s is a Symbol"), Text),
						Forms[0].Kind == EDslFormKind::Symbol);
					TestEqual(*FString::Printf(TEXT("%s keeps its text"), Text),
						Forms[0].StringValue, FString(Text));
				}
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
