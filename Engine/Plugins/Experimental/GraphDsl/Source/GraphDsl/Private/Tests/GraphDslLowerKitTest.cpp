// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "Tests/GraphDslTestFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslLowerKitSpec, "GraphDsl.Core.LowerKit", GraphDslTest::Flags)
	// Kept alive while assertions hold pointers into the parsed forms.
	TArray<FDslForm> Parsed;

	bool ParseInto(const TCHAR* Source)
	{
		TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(Source);
		if (Result.HasError())
		{
			AddError(FString::Printf(TEXT("parse failed: %s"), *Result.GetError().Message));
			return false;
		}
		Parsed = Result.StealValue();
		return true;
	}
END_DEFINE_SPEC(FGraphDslLowerKitSpec)

void FGraphDslLowerKitSpec::Define()
{
	Describe(TEXT("MessageHelpers"), [this]()
	{
		It(TEXT("renders name lists and splits lines preserving empties"), [this]()
		{
			TestEqualSensitive(TEXT("list"), NameListText({ TEXT("Foo"), TEXT("Bar") }), FString(TEXT("[Foo, Bar]")));
			TestEqualSensitive(TEXT("empty list keeps brackets"), NameListText({}), FString(TEXT("[]")));
			const TArray<FString> Lines = SplitLines(TEXT("a\n\nb\n"));
			TestEqual(TEXT("four segments (trailing empty kept)"), Lines.Num(), 4);
			TestEqualSensitive(TEXT("middle empty kept"), Lines[1], FString());

			FDslDanglingComment Dropped;
			Dropped.Line = 7;
			Dropped.Lines = { TEXT("first"), TEXT("second") };
			TestEqualSensitive(TEXT("the one dangling-comment template"), DanglingCommentWarning(Dropped),
				FString(TEXT("comment at line 7 has no form below it to attach to and was dropped: first / second")));
		});
	});

	Describe(TEXT("LowerDiagnostics"), [this]()
	{
		It(TEXT("keeps the first failure, wraps once, and stamps the statement line"), [this]()
		{
			FGraphDslError Error;
			TArray<FString> Warnings;
			FLowerDiagnostics Diags(Error, Warnings);
			TestFalse(TEXT("starts clean"), Diags.Failed());
			Diags.Warn(TEXT("note"));
			Diags.Fail(FName(TEXT("test-root")), EGraphDslErrorKind::BadArgs, TEXT("root cause"));
			Diags.Fail(FName(TEXT("test-noise")), EGraphDslErrorKind::Internal, TEXT("later noise"));
			TestTrue(TEXT("failed"), Diags.Failed());
			TestTrue(TEXT("first kind stands"), Error.Kind == EGraphDslErrorKind::BadArgs);
			TestEqual(TEXT("one item"), Error.Items.Num(), 1);
			TestEqualSensitive(TEXT("first message stands"), Error.Items[0].Message, FString(TEXT("root cause")));

			Diags.WrapForm(TEXT("(bind x (Foo))"), 12);
			Diags.WrapForm(TEXT("(if c ...)"), 40); // outer statement: the inner wrap stands
			TestEqualSensitive(TEXT("wrapped once, innermost statement"),
				Error.Items[0].Message, FString(TEXT("root cause\n  in: (bind x (Foo))")));
			TestEqual(TEXT("the statement's line stamped"), Error.Items[0].Line, 12);

			Diags.SetContextIfEmpty(TEXT("event Foo"));
			Diags.SetContextIfEmpty(TEXT("event Bar"));
			TestEqualSensitive(TEXT("first attribution stands"), Error.Items[0].Context, FString(TEXT("event Foo")));
			TestTrue(TEXT("code token leads the item line"), Error.FormatForModel().Contains(
				TEXT("\n  [test-root] [event Foo line 12] root cause"), ESearchCase::CaseSensitive));

			Diags.AddItem(FName(TEXT("test-second")), TEXT("second finding"));
			TestEqual(TEXT("multi-item append"), Error.Items.Num(), 2);
			TestEqual(TEXT("warnings buffered"), Warnings.Num(), 1);
		});

		It(TEXT("attaches a schema only when its own Fail records"), [this]()
		{
			/** The winning failure carries its schema; a gated later FailWithSchema must not
			 * decorate the root cause with the wrong node's schema. */
			{
				FGraphDslError Error;
				TArray<FString> Warnings;
				FLowerDiagnostics Diags(Error, Warnings);
				Diags.FailWithSchema(FName(TEXT("test-pin")), EGraphDslErrorKind::Schema, TEXT("bad pin"), TEXT("(node A)"), 3);
				Diags.FailWithSchema(FName(TEXT("test-later")), EGraphDslErrorKind::Schema, TEXT("later"), TEXT("(node B)"));
				TestEqualSensitive(TEXT("winning schema stands"), Error.SchemaText, FString(TEXT("(node A)")));
				TestEqual(TEXT("line stamped"), Error.Items[0].Line, 3);
				TestTrue(TEXT("rendered under the Schema tail"),
					Error.FormatForModel().Contains(TEXT("\n\nSchema:\n(node A)"), ESearchCase::CaseSensitive));
			}
			{
				FGraphDslError Error;
				TArray<FString> Warnings;
				FLowerDiagnostics Diags(Error, Warnings);
				Diags.Fail(FName(TEXT("test-root")), EGraphDslErrorKind::BadArgs, TEXT("root cause"));
				Diags.FailWithSchema(FName(TEXT("test-later")), EGraphDslErrorKind::Schema, TEXT("later"), TEXT("(node B)"));
				TestTrue(TEXT("gated call attaches nothing"), Error.SchemaText.IsEmpty());
			}
		});
	});

	Describe(TEXT("PartitionDocuments"), [this]()
	{
		It(TEXT("routes container documents with strict names"), [this]()
		{
			if (!ParseInto(TEXT("(graph Main (bind a (T)))\n(subgraph Prep)")))
			{
				return;
			}
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			TestTrue(TEXT("partitions"), Forms::PartitionDocuments(Parsed,
				{ TEXT("graph"), TEXT("subgraph") }, Documents, Error));
			TestEqual(TEXT("two documents"), Documents.Num(), 2);
			TestEqualSensitive(TEXT("head routed"), Documents[0].Head, FString(TEXT("graph")));
			TestEqualSensitive(TEXT("name read"), Documents[0].Name, FString(TEXT("Main")));
			TestEqualSensitive(TEXT("second head"), Documents[1].Head, FString(TEXT("subgraph")));
			TestTrue(TEXT("form pointers land"), Documents[0].Form == &Parsed[0]);
		});

		It(TEXT("rejects an unknown head with the service's canonical spelling"), [this]()
		{
			if (!ParseInto(TEXT("(graph Main)\n(bind a (T))")))
			{
				return;
			}
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			TestFalse(TEXT("refused"), Forms::PartitionDocuments(Parsed,
				{ TEXT("graph"), TEXT("subgraph") }, Documents, Error));
			TestTrue(TEXT("UnknownHead"), Error.Kind == EGraphDslErrorKind::UnknownHead);
			TestTrue(TEXT("canonical message"), Error.FormatForModel().Contains(
				TEXT("Top-level form 'bind' is not a container or entry. Allowed: graph, subgraph.")));
			TestEqual(TEXT("the form's line"), Error.Items[0].Line, 2);
		});

		It(TEXT("rejects a missing or literal name"), [this]()
		{
			if (!ParseInto(TEXT("(graph)")))
			{
				return;
			}
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			TestFalse(TEXT("nameless refused"), Forms::PartitionDocuments(Parsed, { TEXT("graph") }, Documents, Error));
			TestTrue(TEXT("BadArgs"), Error.Kind == EGraphDslErrorKind::BadArgs);
			TestTrue(TEXT("needs a name"), Error.FormatForModel().Contains(TEXT("(graph ...) needs a name.")));

			if (!ParseInto(TEXT("(graph 42)")))
			{
				return;
			}
			FGraphDslError LiteralError;
			TestFalse(TEXT("literal refused"), Forms::PartitionDocuments(Parsed, { TEXT("graph") }, Documents, LiteralError));
			TestTrue(TEXT("strict-name message"), LiteralError.FormatForModel().Contains(
				TEXT("(graph ...) name must be a name, got: 42")));
		});

		It(TEXT("rejects duplicates case-insensitively, per head"), [this]()
		{
			if (!ParseInto(TEXT("(event Foo)\n(event FOO)")))
			{
				return;
			}
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			TestFalse(TEXT("dup refused"), Forms::PartitionDocuments(Parsed,
				{ TEXT("event"), TEXT("fn") }, Documents, Error));
			TestTrue(TEXT("names the duplicate"), Error.FormatForModel().Contains(TEXT("duplicate (event FOO ...)")));

			// The same name under a different head identifies two documents, not a duplicate.
			if (!ParseInto(TEXT("(event Foo)\n(fn Foo)")))
			{
				return;
			}
			FGraphDslError CrossHead;
			TestTrue(TEXT("cross-head accepted"), Forms::PartitionDocuments(Parsed,
				{ TEXT("event"), TEXT("fn") }, Documents, CrossHead));
			TestEqual(TEXT("two documents"), Documents.Num(), 2);
		});

		It(TEXT("keeps each occurrence of a document the dialect lets repeat"), [this]()
		{
			if (!ParseInto(TEXT("(event Twice 1)\n(event Once)\n(event TWICE 2)")))
			{
				return;
			}
			auto CanRepeat = [](const FString& Head, const FString& Name)
			{
				return Head == TEXT("event") && Name.Equals(TEXT("Twice"), ESearchCase::IgnoreCase);
			};
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			if (!TestTrue(TEXT("repeat accepted"), Forms::PartitionDocuments(Parsed, { TEXT("event") }, CanRepeat, Documents, Error))
				|| !TestEqual(TEXT("three documents"), Documents.Num(), 3))
			{
				return;
			}
			TestEqual(TEXT("in text order"), Documents[2].Name, FString(TEXT("TWICE")));
			TestTrue(TEXT("each occurrence keeps its own form"), Documents[0].Form == &Parsed[0] && Documents[2].Form == &Parsed[2]);

			// Any other name is still a duplicate.
			if (!ParseInto(TEXT("(event Twice)\n(event Once)\n(event once)")))
			{
				return;
			}
			FGraphDslError Duplicate;
			TestFalse(TEXT("other duplicate refused"), Forms::PartitionDocuments(Parsed, { TEXT("event") }, CanRepeat, Documents, Duplicate));
			TestTrue(TEXT("names the duplicate"), Duplicate.FormatForModel().Contains(TEXT("duplicate (event once ...)")));
		});

		It(TEXT("repeats a name only when every spelling of it may repeat"), [this]()
		{
			// Names fold case for duplicates, so a predicate that does not fold case must hold for the earlier spelling too.
			auto CanRepeatExact = [](const FString& Head, const FString& Name)
			{
				return Head == TEXT("event") && Name.Equals(TEXT("Twice"), ESearchCase::CaseSensitive);
			};
			TArray<Forms::FDslDocument> Documents;
			for (const TCHAR* Text : { TEXT("(event twice)\n(event Twice)"), TEXT("(event Twice)\n(event twice)") })
			{
				if (!ParseInto(Text))
				{
					return;
				}
				FGraphDslError Duplicate;
				TestFalse(FString::Printf(TEXT("refused: %s"), Text), Forms::PartitionDocuments(Parsed, { TEXT("event") }, CanRepeatExact, Documents, Duplicate));
			}
		});
	});

	Describe(TEXT("MatchScopedDocument"), [this]()
	{
		It(TEXT("matches one case-insensitive document and refuses the rest"), [this]()
		{
			if (!ParseInto(TEXT("(subgraph prep)")))
			{
				return;
			}
			TArray<Forms::FDslDocument> Documents;
			FGraphDslError Error;
			TestTrue(TEXT("partitions"), Forms::PartitionDocuments(Parsed,
				{ TEXT("graph"), TEXT("subgraph") }, Documents, Error));

			// Case-insensitive name match, head required.
			TestNotNull(TEXT("matched"), Forms::MatchScopedDocument(
				Documents, TEXT("Prep"), TEXT("Prep"), TEXT("subgraph"), Error));

			// Name mismatch: canonical no-rename error.
			FGraphDslError Mismatch;
			TestNull(TEXT("mismatch refused"), Forms::MatchScopedDocument(
				Documents, TEXT("Other"), TEXT("Other"), TEXT("subgraph"), Mismatch));
			TestTrue(TEXT("BadArgs"), Mismatch.Kind == EGraphDslErrorKind::BadArgs);
			TestTrue(TEXT("states the mismatch"), Mismatch.FormatForModel().Contains(TEXT("does not match")));

			// Head mismatch.
			FGraphDslError WrongHead;
			TestNull(TEXT("wrong head refused"), Forms::MatchScopedDocument(
				Documents, TEXT("prep"), TEXT("prep"), TEXT("graph"), WrongHead));
			TestTrue(TEXT("names the offending head"), WrongHead.FormatForModel().Contains(TEXT("(subgraph ...)")));

			// Count != 1.
			FGraphDslError Empty;
			TestNull(TEXT("empty refused"), Forms::MatchScopedDocument(
				TArray<Forms::FDslDocument>(), TEXT("prep"), TEXT("prep"), TEXT("subgraph"), Empty));
			TestTrue(TEXT("lists what arrived"), Empty.FormatForModel().Contains(TEXT("got: []")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
