// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslRefs.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslRefsSpec, "GraphDsl.Core.Refs", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslRefsSpec)

void FGraphDslRefsSpec::Define()
{
	Describe(TEXT("NoteText"), [this]()
	{
		It(TEXT("encodes newlines and backslashes for the one-line comment model"), [this]()
		{
			TestEqual(TEXT("plain text passes through"),
				Refs::EncodeNoteText(TEXT("hello world")), FString(TEXT("hello world")));
			TestEqual(TEXT("newline becomes \\n, backslash doubles"),
				Refs::EncodeNoteText(TEXT("line1\nC:\\dir")), FString(TEXT("line1\\nC:\\\\dir")));
			TestEqual(TEXT("CR line endings normalize to LF first"),
				Refs::EncodeNoteText(TEXT("a\r\nb\rc")), FString(TEXT("a\\nb\\nc")));
			TestEqual(TEXT("edge spaces drop as the parser drops them; an edge newline stays"),
				Refs::EncodeNoteText(TEXT(" tag \nnext \n")), FString(TEXT("tag \\nnext \\n")));
		});

		It(TEXT("decodes what encode produced, byte for byte"), [this]()
		{
			const FString Original = TEXT("line1\nC:\\dir\\nfile\n\\");
			TestEqual(TEXT("decode(encode(x)) == x"),
				Refs::DecodeNoteText(Refs::EncodeNoteText(Original)), Original);
		});

		It(TEXT("keeps a lone backslash verbatim and canonicalizes it on re-encode"), [this]()
		{
			/** In hand-authored text, '\x' is not an escape and decodes unchanged. Re-encoding
			 * escapes the backslash, and the result is then stable. */
			TestEqual(TEXT("lone backslash decodes verbatim"),
				Refs::DecodeNoteText(TEXT("C:\\xyz")), FString(TEXT("C:\\xyz")));
			const FString Canonical = Refs::EncodeNoteText(Refs::DecodeNoteText(TEXT("C:\\xyz")));
			TestEqual(TEXT("re-encode canonicalizes"), Canonical, FString(TEXT("C:\\\\xyz")));
			TestEqual(TEXT("canonical form is stable"),
				Refs::EncodeNoteText(Refs::DecodeNoteText(Canonical)), Canonical);
		});

		It(TEXT("resolves a note from the node form's trailing comment, else the bind form's"), [this]()
		{
			FDslForm Node = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("Type")) });
			FDslForm Bind = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")), FDslForm::MakeSymbol(TEXT("a")), Node });
			TestEqual(TEXT("no comments, no note"), Refs::ResolveNodeNote(&Node, &Bind), FString());
			Bind.TrailingComment = TEXT("bind\\nnote");
			TestEqual(TEXT("bind trailing decodes"), Refs::ResolveNodeNote(&Node, &Bind), FString(TEXT("bind\nnote")));
			Node.TrailingComment = TEXT("node note");
			TestEqual(TEXT("node form wins"), Refs::ResolveNodeNote(&Node, &Bind), FString(TEXT("node note")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
