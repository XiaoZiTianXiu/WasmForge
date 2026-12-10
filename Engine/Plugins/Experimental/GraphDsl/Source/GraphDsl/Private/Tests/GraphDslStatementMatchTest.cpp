// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/DslReservedHeads.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslStatementMatch.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestStatementDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace StatementMatchTest
{
	using FStatementAsset = UE::GraphDsl::TestKit::TGraphDslAssetFixture<UGraphDslTestAsset>;

	static constexpr const TCHAR* FiveDoc = TEXT(
		"(event A\n"
		"\t(Print :text \"1\")\n"
		"\t(Print :text \"2\")\n"
		"\t(Print :text \"3\")\n"
		"\t(Print :text \"4\")\n"
		"\t(Print :text \"5\"))\n"
		"(event B\n"
		"\t(Print :text \"b1\")\n"
		"\t(Print :text \"b2\"))\n"
		"(fn C\n"
		"\t(Print :text \"c1\"))\n");
}

/** Statement-aligned edits: untouched statements keep their node identity, changed ones apply only
 *  their difference, and entry-level changes touch only the affected entry. */
BEGIN_DEFINE_SPEC(FGraphDslStatementMatchSpec, "GraphDsl.Planner.StatementMatch", GraphDslTest::Flags)
	TSharedPtr<FTestStatementGraphDslDomain> Domain;
	TUniquePtr<FGraphDslService> Service;

	// Seeds the asset, reads it, and clears the call log; returns the read's text and revision.
	bool SeedAndRead(const FString& AssetPath, const TCHAR* Dsl, FString& OutText, FString& OutRevision)
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, AssetPath, Dsl, FString());
		if (!Write.IsValid())
		{
			AddError(FString::Printf(TEXT("seed write failed: %s"), *Write.GetError().FormatForModel()));
			return false;
		}
		if (!ReadBack(AssetPath, OutText, OutRevision))
		{
			return false;
		}
		Domain->CallLog.Reset();
		return true;
	}

	bool ReadBack(const FString& AssetPath, FString& OutText, FString& OutRevision)
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, AssetPath, FString(), false);
		if (!Read.IsValid())
		{
			AddError(FString::Printf(TEXT("read failed: %s"), *Read.GetError().FormatForModel()));
			return false;
		}
		OutText = Read.GetValue().Dsl;
		OutRevision = Read.GetValue().Revision;
		return true;
	}

	// Runs one edit and reports its error; the result is valid only when it returns true.
	bool EditOk(const FString& AssetPath, const FString& Revision, const FString& OldText, const FString& NewText, FGraphDslResult& OutResult)
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain, AssetPath, { { OldText, NewText, false } }, Revision, FString());
		if (!Result.IsValid())
		{
			AddError(FString::Printf(TEXT("edit failed: %s"), *Result.GetError().FormatForModel()));
			return false;
		}
		OutResult = Result.StealValue();
		return true;
	}

	const FTestDslEntry* FindEntry(const UGraphDslTestAsset* Asset, const TCHAR* Name)
	{
		return Asset->Entries.FindByPredicate([Name](const FTestDslEntry& Entry) { return Entry.Name.Equals(Name, ESearchCase::CaseSensitive); });
	}

	TArray<FString> NodeIds(const UGraphDslTestAsset* Asset, const TCHAR* Name)
	{
		TArray<FString> Ids;
		if (const FTestDslEntry* Entry = FindEntry(Asset, Name))
		{
			for (const FTestDslNode& Node : Entry->Nodes)
			{
				Ids.Add(Node.Id);
			}
		}
		return Ids;
	}

	TArray<FString> OpsStartingWith(const TCHAR* Prefix)
	{
		return Domain->CallLog.FilterByPredicate([Prefix](const FString& Op) { return Op.StartsWith(Prefix, ESearchCase::CaseSensitive); });
	}

	// Every logged mutation is scoped to the given entry.
	void TestOpsOnlyIn(const TCHAR* Where)
	{
		for (const FString& Op : Domain->CallLog)
		{
			TestTrue(FString::Printf(TEXT("'%s' stays inside%s"), *Op, Where), Op.EndsWith(Where, ESearchCase::CaseSensitive));
		}
	}
END_DEFINE_SPEC(FGraphDslStatementMatchSpec)

void FGraphDslStatementMatchSpec::Define()
{
	BeforeEach([this]()
	{
		Service = MakeUnique<FGraphDslService>();
		Domain = MakeShared<FTestStatementGraphDslDomain>();
	});

	AfterEach([this]()
	{
		Service.Reset();
		Domain.Reset();
	});

	It(TEXT("AlignStatementsReportsEachKind"), [this]()
	{
		const TArray<FDslForm> Base = GraphDslTest::ParseOk(TEXT("(Print :text \"a\") (Print :text \"b\" :!pos [1 2]) (Log :n 1) (Wait :t 2)"));
		const TArray<FDslForm> Desired = GraphDslTest::ParseOk(TEXT("(Print :text \"a\") ; moved\n(Print :text \"b\") (Log :n 5) (Beep) (Wait :t 2)"));
		const TArray<FStatementMatch> Matches = AlignStatements(Base, Desired);
		if (!TestEqual(TEXT("one match per statement"), Matches.Num(), 5))
		{
			return;
		}
		const EStatementMatchKind Kinds[] = { EStatementMatchKind::Unchanged, EStatementMatchKind::Unchanged,
			EStatementMatchKind::Changed, EStatementMatchKind::Added, EStatementMatchKind::Unchanged };
		const int32 BaseIndices[] = { 0, 1, 2, INDEX_NONE, 3 };
		const int32 DesiredIndices[] = { 0, 1, 2, 3, 4 };
		for (int32 Index = 0; Index < Matches.Num(); ++Index)
		{
			TestTrue(FString::Printf(TEXT("match %d kind"), Index), Matches[Index].Kind == Kinds[Index]);
			TestEqual(FString::Printf(TEXT("match %d baseline"), Index), Matches[Index].BaselineIndex, BaseIndices[Index]);
			TestEqual(FString::Printf(TEXT("match %d desired"), Index), Matches[Index].DesiredIndex, DesiredIndices[Index]);
		}
		const TArray<FStatementMatch> Removed = AlignStatements(Base, TConstArrayView<FDslForm>(Base).Left(1));
		TestTrue(TEXT("dropped statements are Removed"), Removed.Num() == 4
			&& Removed[1].Kind == EStatementMatchKind::Removed && Removed[1].BaselineIndex == 1 && Removed[1].DesiredIndex == INDEX_NONE);
	});

	It(TEXT("InsertMiddleCreatesOneNode"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchInsert"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> Before = NodeIds(Fixture.Asset, TEXT("A"));
		const TArray<FString> OthersBefore = NodeIds(Fixture.Asset, TEXT("B"));
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT("(Print :text \"2\")"), TEXT("(Print :text \"2\")\n\t(Print :text \"x\")"), Result)) { return; }

		TestTrue(TEXT("fast path kept"), Result.bUsedFastPath);
		TestEqual(TEXT("no fallbacks"), Result.EntryFallbacks, 0);
		TestEqual(TEXT("the aligned hook ran once"), Domain->MatchedLowerCount, 1);
		const TArray<FString> Creates = OpsStartingWith(TEXT("CreateNode"));
		TestEqual(TEXT("exactly one node created"), Creates.Num(), 1);
		TestEqual(TEXT("no node deleted"), OpsStartingWith(TEXT("DeleteNode")).Num(), 0);
		TestEqual(TEXT("no value touched"), OpsStartingWith(TEXT("SetValue")).Num(), 0);
		TestOpsOnlyIn(TEXT(" @event A"));

		const TArray<FString> After = NodeIds(Fixture.Asset, TEXT("A"));
		if (!TestEqual(TEXT("six statements"), After.Num(), 6) || Before.Num() != 5) { return; }
		const FString& Inserted = After[2];
		TestFalse(TEXT("the inserted node is new"), Before.Contains(Inserted));
		TArray<FString> Survivors = After;
		Survivors.RemoveAt(2);
		TestEqual(TEXT("every other node kept its id and order"), Survivors, Before);
		TestEqual(TEXT("sibling entries kept their ids"), NodeIds(Fixture.Asset, TEXT("B")), OthersBefore);

		const FString Where = TEXT(" @event A");
		TestEqual(TEXT("only the neighbours are rewired"), Domain->CallLog, TArray<FString>{
			FString::Printf(TEXT("CreateNode(%s)"), *Inserted) + Where,
			FString::Printf(TEXT("Disconnect(%s->%s)"), *Before[1], *Before[2]) + Where,
			FString::Printf(TEXT("Connect(%s->%s)"), *Before[1], *Inserted) + Where,
			FString::Printf(TEXT("Connect(%s->%s)"), *Inserted, *Before[2]) + Where,
		});
	});

	It(TEXT("ChangedValueSetsValueOnly"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchChanged"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> Before = NodeIds(Fixture.Asset, TEXT("A"));
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT(":text \"3\""), TEXT(":text \"z\""), Result)) { return; }

		TestTrue(TEXT("fast path kept"), Result.bUsedFastPath);
		if (!TestEqual(TEXT("five statements before the edit"), Before.Num(), 5)) { return; }
		TestEqual(TEXT("exactly one SetValue and nothing else"), Domain->CallLog,
			TArray<FString>{ FString::Printf(TEXT("SetValue(%s.text) @event A"), *Before[2]) });
		TestEqual(TEXT("node ids unchanged"), NodeIds(Fixture.Asset, TEXT("A")), Before);
		const FTestDslEntry* Entry = FindEntry(Fixture.Asset, TEXT("A"));
		if (!TestNotNull(TEXT("entry A"), Entry) || !TestEqual(TEXT("five statements after the edit"), Entry->Nodes.Num(), 5)) { return; }
		TestTrue(TEXT("the value changed"), Entry->Nodes[2].Values.Num() == 1
			&& Entry->Nodes[2].Values[0].ValueText == TEXT("\"z\""));
	});

	// A service-owned :!id pair among the body statements is stripped before lowering, so it must not shift the alignment.
	It(TEXT("EntryIdPairKeepsStatementIndices"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchIdPair"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> Before = NodeIds(Fixture.Asset, TEXT("A"));
		if (!TestEqual(TEXT("five statements before the edit"), Before.Num(), 5)) { return; }
		TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain, Fixture.Path, {
			{ TEXT("(Print :text \"1\")"), TEXT("(Print :text \"1\") :!id \"stray\""), false },
			{ TEXT(":text \"4\""), TEXT(":text \"four\""), false } }, Revision, FString());
		if (!Result.IsValid())
		{
			AddError(FString::Printf(TEXT("edit failed: %s"), *Result.GetError().FormatForModel()));
			return;
		}
		TestEqual(TEXT("no node created"), OpsStartingWith(TEXT("CreateNode")).Num(), 0);
		TestEqual(TEXT("no node deleted"), OpsStartingWith(TEXT("DeleteNode")).Num(), 0);
		TestEqual(TEXT("node ids unchanged"), NodeIds(Fixture.Asset, TEXT("A")), Before);
		const FTestDslEntry* Entry = FindEntry(Fixture.Asset, TEXT("A"));
		if (!TestNotNull(TEXT("entry A"), Entry) || !TestEqual(TEXT("five statements after the edit"), Entry->Nodes.Num(), 5)) { return; }
		TestTrue(TEXT("the edited statement's node holds the new value"), Entry->Nodes[3].Values.Num() == 1
			&& Entry->Nodes[3].Values[0].ValueText == TEXT("\"four\""));
	});

	It(TEXT("DeleteStatementRemovesItsNodes"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchDelete"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> Before = NodeIds(Fixture.Asset, TEXT("A"));
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT("(Print :text \"2\")\n  (Print :text \"3\")"), TEXT("(Print :text \"2\")"), Result)) { return; }

		TestTrue(TEXT("fast path kept"), Result.bUsedFastPath);
		if (!TestEqual(TEXT("five statements before the edit"), Before.Num(), 5)) { return; }
		TestEqual(TEXT("exactly that statement's node is deleted"), OpsStartingWith(TEXT("DeleteNode")),
			TArray<FString>{ FString::Printf(TEXT("DeleteNode(%s) @event A"), *Before[2]) });
		TestEqual(TEXT("nothing created"), OpsStartingWith(TEXT("CreateNode")).Num(), 0);
		TestOpsOnlyIn(TEXT(" @event A"));
		TArray<FString> Expected = Before;
		Expected.RemoveAt(2);
		TestEqual(TEXT("the other nodes kept their ids"), NodeIds(Fixture.Asset, TEXT("A")), Expected);
	});

	It(TEXT("AddEntryLeavesOthers"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchAddEntry"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> A = NodeIds(Fixture.Asset, TEXT("A"));
		const TArray<FString> B = NodeIds(Fixture.Asset, TEXT("B"));
		const TArray<FString> C = NodeIds(Fixture.Asset, TEXT("C"));
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT("(fn C"), TEXT("(event D\n\t(Print :text \"d1\"))\n(fn C"), Result)) { return; }

		TestTrue(TEXT("fast path kept"), Result.bUsedFastPath);
		TestEqual(TEXT("only the new entry is lowered"), Domain->CallLog, TArray<FString>{ TEXT("LowerEntry @event D") });
		TestOpsOnlyIn(TEXT(" @event D"));
		TestEqual(TEXT("A untouched"), NodeIds(Fixture.Asset, TEXT("A")), A);
		TestEqual(TEXT("B untouched"), NodeIds(Fixture.Asset, TEXT("B")), B);
		TestEqual(TEXT("C untouched"), NodeIds(Fixture.Asset, TEXT("C")), C);
		TestEqual(TEXT("D exists"), NodeIds(Fixture.Asset, TEXT("D")).Num(), 1);
	});

	It(TEXT("RemoveEntryLeavesOthers"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchRemoveEntry"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> A = NodeIds(Fixture.Asset, TEXT("A"));
		const TArray<FString> C = NodeIds(Fixture.Asset, TEXT("C"));
		const int32 BStart = Text.Find(TEXT("(event B"), ESearchCase::CaseSensitive);
		const int32 CStart = Text.Find(TEXT("(fn C"), ESearchCase::CaseSensitive);
		if (!TestTrue(TEXT("entries found in the text"), BStart != INDEX_NONE && CStart > BStart)) { return; }
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, Text.Mid(BStart, CStart - BStart), TEXT("(event B :!delete)\n"), Result)) { return; }

		TestTrue(TEXT("fast path kept"), Result.bUsedFastPath);
		TestEqual(TEXT("only the tombstoned entry is deleted"), Domain->CallLog, TArray<FString>{ TEXT("DeleteEntry @event B") });
		TestEqual(TEXT("two entries remain"), Fixture.Asset->Entries.Num(), 2);
		TestEqual(TEXT("A untouched"), NodeIds(Fixture.Asset, TEXT("A")), A);
		TestEqual(TEXT("C untouched"), NodeIds(Fixture.Asset, TEXT("C")), C);
		TestFalse(TEXT("B is gone from the text"), Result.Dsl.Contains(TEXT("(event B")));
	});

	It(TEXT("FormattingOnlyEditIsNoOp"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchFormatting"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> A = NodeIds(Fixture.Asset, TEXT("A"));

		struct FVariant
		{
			const TCHAR* Label;
			TFunction<FString(const FString&)> Rewrite;
		};
		const FVariant Variants[] =
		{
			{ TEXT("re-indented"), [](const FString& In) { return In.Replace(TEXT("  ("), TEXT("\t    (")).Replace(TEXT(" :text"), TEXT("   :text")); } },
			{ TEXT("commented"), [](const FString& In)
				{
					return In.Replace(TEXT("  (Print :text \"2\")"), TEXT("  ; why this prints\n  (Print :text \"2\") ; trailing"));
				} },
			{ TEXT("CRLF"), [](const FString& In) { return In.Replace(TEXT("\n"), TEXT("\r\n")); } },
		};
		for (const FVariant& Variant : Variants)
		{
			FString Current, CurrentRevision;
			if (!ReadBack(Fixture.Path, Current, CurrentRevision)) { return; }
			Domain->CallLog.Reset();
			const FString Rewritten = Variant.Rewrite(Current);
			if (!TestNotEqual(FString::Printf(TEXT("%s text differs"), Variant.Label), Rewritten, Current)) { continue; }
			FGraphDslResult Result;
			if (!EditOk(Fixture.Path, CurrentRevision, Current, Rewritten, Result)) { return; }
			TestEqual(FString::Printf(TEXT("%s edit logs zero ops"), Variant.Label), Domain->CallLog, TArray<FString>());
			TestEqual(FString::Printf(TEXT("%s edit keeps node ids"), Variant.Label), NodeIds(Fixture.Asset, TEXT("A")), A);
			TestEqual(FString::Printf(TEXT("%s edit has no fallback"), Variant.Label), Result.EntryFallbacks, 0);
		}
	});

	It(TEXT("UndecidableFallsBackToEntry"), [this]()
	{
		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchUndecidable"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, StatementMatchTest::FiveDoc, Text, Revision)) { return; }
		const TArray<FString> B = NodeIds(Fixture.Asset, TEXT("B"));
		const TArray<FString> C = NodeIds(Fixture.Asset, TEXT("C"));
		// Either new statement is an equally good edit of the old one, so matching cannot decide.
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT("(Print :text \"3\")"), TEXT("(Print :text \"p\")\n\t(Print :text \"q\")"), Result)) { return; }

		TestEqual(TEXT("one entry fell back"), Result.EntryFallbacks, 1);
		TestTrue(TEXT("no document rebuild"), Result.bUsedFastPath);
		TestEqual(TEXT("only that entry is rebuilt"), Domain->CallLog, TArray<FString>{ TEXT("LowerEntry @event A") });
		TestEqual(TEXT("the aligned hook was not used"), Domain->MatchedLowerCount, 0);
		TestEqual(TEXT("B untouched"), NodeIds(Fixture.Asset, TEXT("B")), B);
		TestEqual(TEXT("C untouched"), NodeIds(Fixture.Asset, TEXT("C")), C);
		TestEqual(TEXT("A has the new statements"), NodeIds(Fixture.Asset, TEXT("A")).Num(), 6);
	});

	It(TEXT("SignatureSectionsAreNotStatements"), [this]()
	{
		const FDslReservedHead* Returns = FindReservedHead(TEXT("returns"));
		const FDslReservedHead* Locals = FindReservedHead(TEXT("locals"));
		TestTrue(TEXT("returns is a signature section"), Returns != nullptr && Returns->bSignatureSection);
		TestTrue(TEXT("locals is a signature section"), Locals != nullptr && Locals->bSignatureSection);

		StatementMatchTest::FStatementAsset Fixture(TEXT("/Temp/GraphDslStatementMatchSignature"));
		FString Text, Revision;
		if (!SeedAndRead(Fixture.Path, TEXT(
			"(fn F\n"
			"\t(returns (R :type int))\n"
			"\t(locals (L :type int))\n"
			"\t(Print :text \"1\")\n"
			"\t(Print :text \"2\"))\n"), Text, Revision)) { return; }

		// A body edit aligns the two statements only.
		FGraphDslResult Result;
		if (!EditOk(Fixture.Path, Revision, TEXT(":text \"2\""), TEXT(":text \"z\""), Result)) { return; }
		TestEqual(TEXT("the aligned hook ran"), Domain->MatchedLowerCount, 1);
		if (TestEqual(TEXT("only the statements are aligned"), Domain->LastMatches.Num(), 2))
		{
			for (const FStatementMatch& Match : Domain->LastMatches)
			{
				TestTrue(TEXT("matches index past the signature"), Match.BaselineIndex >= 4 && Match.DesiredIndex >= 4);
			}
			TestTrue(TEXT("unchanged then changed"), Domain->LastMatches[0].Kind == EStatementMatchKind::Unchanged
				&& Domain->LastMatches[1].Kind == EStatementMatchKind::Changed);
		}
		TestEqual(TEXT("one SetValue"), OpsStartingWith(TEXT("SetValue")).Num(), 1);

		// A locals edit is a signature change: the entry rebuilds instead of matching statements.
		if (!ReadBack(Fixture.Path, Text, Revision)) { return; }
		Domain->CallLog.Reset();
		if (!EditOk(Fixture.Path, Revision, TEXT("(L :type int)"), TEXT("(L :type float)"), Result)) { return; }
		TestEqual(TEXT("the entry rebuilds"), Domain->CallLog, TArray<FString>{ TEXT("LowerEntry @fn F") });
		TestEqual(TEXT("the aligned hook did not run again"), Domain->MatchedLowerCount, 1);
		TestEqual(TEXT("no matching fallback is counted"), Result.EntryFallbacks, 0);
		const FTestDslEntry* Entry = FindEntry(Fixture.Asset, TEXT("F"));
		TestTrue(TEXT("both sections stay in the signature"), Entry != nullptr && Entry->Signature.Num() == 2 && Entry->Nodes.Num() == 2);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
