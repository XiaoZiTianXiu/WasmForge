// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/GraphDslDocs.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestDomain.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace ServiceTest
{
	// Minimal domain for service-owned container-head validation.
	class FHeadDeclaringDomain : public IGraphDslDomain
	{
	public:
		FHeadDeclaringDomain()
		{
			Info.DomainName = FName(TEXT("HeadDeclaring"));
			Info.AssetClasses = { UGraphDslTestAsset::StaticClass() };
			Info.ContainerHeads = { TEXT("graph"), TEXT("entry") };
		}
		virtual const FGraphDslDomainInfo& GetInfo() const override { return Info; }
		virtual bool Raise(UObject*, const FString&, TArray<FDslForm>&, FGraphDslError&) override { return true; }
		virtual bool Lower(UObject*, const FString&, const TArray<FDslForm>&, TArray<FString>&, FGraphDslError&) override { return true; }
	private:
		FGraphDslDomainInfo Info;
	};

	using FServiceTestAsset = UE::GraphDsl::TestKit::TGraphDslAssetFixture<UGraphDslTestAsset>;
}

BEGIN_DEFINE_SPEC(FGraphDslServiceSpec, "GraphDsl.Service", GraphDslTest::Flags)
	TSharedPtr<FTestGraphDslDomain> Domain;
	TUniquePtr<FGraphDslService> Service;

	// Writes and reads the fixture, returning the revision required by Edit.
	FString SeedAndRead(const FString& AssetPath, const TCHAR* Dsl)
	{
		Service->Write(*Domain, AssetPath, Dsl, FString());
		TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Read =
			Service->Read(*Domain, AssetPath, FString(), false);
		if (!Read.IsValid())
		{
			AddError(FString::Printf(TEXT("seed read failed: %s"), *Read.GetError().FormatForModel()));
			return FString();
		}
		return Read.GetValue().Revision;
	}

	// Transaction rollback is unavailable when a commandlet has no editor.
	bool RequireEditor()
	{
		if (GEditor == nullptr)
		{
			AddWarning(TEXT("No GEditor; skipping (needs the editor transaction system)."));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FGraphDslServiceSpec)

void FGraphDslServiceSpec::Define()
{
	BeforeEach([this]()
	{
		Service = MakeUnique<FGraphDslService>();
		Domain = MakeShared<FTestGraphDslDomain>();
	});

	AfterEach([this]()
	{
		Service.Reset();
		Domain.Reset();
	});

	Describe(TEXT("Read/Write"), [this]()
	{
		It(TEXT("round-trips a document written then re-read"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceRoundTrip"));

			const FString Dsl = TEXT("(bind A (Source :value 1))\n(bind B (Sink :in A))\n");
			TValueOrError<FGraphDslResult, FGraphDslError> WriteResult = Service->Write(*Domain, Fixture.Path, Dsl, FString());
			TestTrue(TEXT("write succeeded"), WriteResult.IsValid());
			if (!WriteResult.IsValid())
			{
				AddError(WriteResult.GetError().FormatForModel());
				return;
			}
			TestEqual(TEXT("two nodes on asset"), Fixture.Asset->Nodes.Num(), 2);
			TestEqual(TEXT("one edge on asset"), Fixture.Asset->Edges.Num(), 1);

			TValueOrError<FGraphDslResult, FGraphDslError> ReadResult = Service->Read(*Domain, Fixture.Path, FString(), false);
			TestTrue(TEXT("read succeeded"), ReadResult.IsValid());
			if (ReadResult.IsValid())
			{
				TestEqual(TEXT("write text == read text"), WriteResult.GetValue().Dsl, ReadResult.GetValue().Dsl);
				TestEqual(TEXT("write revision == read revision"), WriteResult.GetValue().Revision, ReadResult.GetValue().Revision);
			}
		});

		It(TEXT("flags a result the caller can predict byte-for-byte"), [this]()
		{
			// The tool may omit canonical text only when it exactly matches the input.
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceDslMatches"));
			TValueOrError<FGraphDslResult, FGraphDslError> First =
				Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			if (!TestTrue(TEXT("first write ok"), First.IsValid()))
			{
				return;
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Canonical =
				Service->Write(*Domain, Fixture.Path, First.GetValue().Dsl, FString());
			if (TestTrue(TEXT("canonical write ok"), Canonical.IsValid()))
			{
				TestTrue(TEXT("canonical write matches input"), Canonical.GetValue().bDslMatchesInput);
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Reflowed =
				Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1)) (bind B (Sink))\n"), FString());
			if (TestTrue(TEXT("reflowed write ok"), Reflowed.IsValid()))
			{
				TestFalse(TEXT("reflowed write does not match input"), Reflowed.GetValue().bDslMatchesInput);
				TestTrue(TEXT("reflowed result carries the text"), !Reflowed.GetValue().Dsl.IsEmpty());
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Fresh = Service->Read(*Domain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("read ok"), Fresh.IsValid()))
			{
				return;
			}
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 2"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edited =
				Service->Edit(*Domain, Fixture.Path, Edits, Fresh.GetValue().Revision);
			if (TestTrue(TEXT("edit ok"), Edited.IsValid()))
			{
				TestTrue(TEXT("edit matches the patched text"), Edited.GetValue().bDslMatchesInput);
			}
		});

		It(TEXT("rejects a scope with an empty segment at every entry point"), [this]()
		{
			// Scope segments must be non-empty, and invalid syntax is rejected before domain routing.
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceScopeSpelling"));
			for (const TCHAR* Scope : { TEXT("a//b"), TEXT("a/"), TEXT("/a") })
			{
				TValueOrError<FGraphDslResult, FGraphDslError> ReadResult = Service->Read(*Domain, Fixture.Path, Scope, false);
				if (TestTrue(FString::Printf(TEXT("read '%s' errored"), Scope), ReadResult.HasError()))
				{
					TestTrue(TEXT("BadArgs kind"), ReadResult.GetError().Kind == EGraphDslErrorKind::BadArgs);
					TestTrue(TEXT("names the empty segment"),
						ReadResult.GetError().FormatForModel().Contains(TEXT("empty segment")));
				}
			}
			TValueOrError<FGraphDslResult, FGraphDslError> WriteResult =
				Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source))\n"), TEXT("a//b"));
			TestTrue(TEXT("write errored"), WriteResult.HasError());
			TValueOrError<FGraphDslResult, FGraphDslError> EditResult =
				Service->Edit(*Domain, Fixture.Path, {}, TEXT("rev"), TEXT("a//b"));
			if (TestTrue(TEXT("edit errored"), EditResult.HasError()))
			{
				TestTrue(TEXT("edit refuses on the spelling, not the missing session"),
					EditResult.GetError().Kind == EGraphDslErrorKind::BadArgs);
			}
		});
	});

	Describe(TEXT("AutoLayout"), [this]()
	{
		It(TEXT("injected position lands on the node form and survives Lower"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceAutoLayout"));
			// The reference forces distinct positions, proving generated :!pos metadata reached Lower.
			const FString Dsl = TEXT("(bind A (Source :value 1))\n(bind B (Sink A))\n");
			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, Fixture.Path, Dsl, FString());
			TestTrue(TEXT("write ok"), Write.IsValid());
			if (!Write.IsValid())
			{
				AddError(Write.GetError().FormatForModel());
				return;
			}
			TestEqual(TEXT("two nodes"), Fixture.Asset->Nodes.Num(), 2);
			if (Fixture.Asset->Nodes.Num() == 2)
			{
				const int32 IndexA = Fixture.Asset->FindNodeIndex(UGraphDslTestAsset::MakeInternalNodeId(TEXT("A")));
				TestTrue(TEXT("A index found"), IndexA != INDEX_NONE);
				if (IndexA != INDEX_NONE)
				{
					// A tucks beneath B, so its positive Y proves the position was applied.
					TestTrue(TEXT("A has a non-origin Y"), Fixture.Asset->Nodes[IndexA].Pos.Y > 0);
				}
			}
		});
	});

	Describe(TEXT("HeadValidation"), [this]()
	{
		It(TEXT("rejects a top-level head that is neither a container nor an entry"), [this]()
		{
			// A domain that declares container/entry heads makes the service's validation run.
			ServiceTest::FHeadDeclaringDomain HeadDomain;
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceBadHead"));
			// "widget" is not among the declared graph/entry heads.
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Write(HeadDomain, Fixture.Path, TEXT("(widget 1 2)\n"), FString());
			TestTrue(TEXT("write failed"), Result.HasError());
			if (Result.HasError())
			{
				TestTrue(TEXT("unknown-head kind"), Result.GetError().Kind == EGraphDslErrorKind::UnknownHead);
				TestTrue(TEXT("lists allowed heads"), Result.GetError().FormatForModel().Contains(TEXT("graph")));
			}
		});
	});

	Describe(TEXT("Rollback"), [this]()
	{
		It(TEXT("leaves the asset unchanged when Lower fails"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceRollback"));
			Fixture.Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Original"), TEXT("T")));

			Domain->bFailNextLower = true;
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Write(*Domain, Fixture.Path, TEXT("(bind New (T))\n"), FString());
			TestTrue(TEXT("write failed"), Result.HasError());
			// Lower mutates before failing, so only a real undo can restore the original array.
			TestEqual(TEXT("one node after rollback"), Fixture.Asset->Nodes.Num(), 1);
			if (Fixture.Asset->Nodes.Num() == 1)
			{
				TestEqual(TEXT("survivor is Original"), Fixture.Asset->Nodes[0].Name, FString(TEXT("Original")));
			}
			// EndMutation must have been told the write failed.
			TestTrue(TEXT("EndMutation(false)"), Domain->CallLog.Contains(FString(TEXT("EndMutation(false)"))));
		});

		It(TEXT("rolls back when the post-write verification Raise fails"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceRaiseRollback"));
			Fixture.Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Original"), TEXT("T")));

			// A verification failure after mutation must undo the completed Lower.
			Domain->bFailNextRaise = true;
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Write(*Domain, Fixture.Path, TEXT("(bind New (T))\n"), FString());
			TestTrue(TEXT("write failed"), Result.HasError());
			TestEqual(TEXT("one node after rollback"), Fixture.Asset->Nodes.Num(), 1);
			if (Fixture.Asset->Nodes.Num() == 1)
			{
				TestEqual(TEXT("survivor is Original"), Fixture.Asset->Nodes[0].Name, FString(TEXT("Original")));
			}
			// EndMutation succeeds before verification; the transaction still restores state.
			TestTrue(TEXT("Lower ran"), Domain->CallLog.Contains(FString(TEXT("Lower"))));
			TestTrue(TEXT("EndMutation(true) recorded"), Domain->CallLog.Contains(FString(TEXT("EndMutation(true)"))));
		});

		It(TEXT("rolls back when VerifyAfterMutation fails, on both mutation paths"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceVerifyRollback"));

			// Seed through the service so an edit session exists.
			TValueOrError<FGraphDslResult, FGraphDslError> Seed =
				Service->Write(*Domain, Fixture.Path, TEXT("(bind A (T :v 1))\n"), FString());
			if (!TestTrue(TEXT("seed ok"), Seed.IsValid()))
			{
				return;
			}
			const int32 VerifiesAfterSeed = Domain->VerifyCount;
			TestTrue(TEXT("the write path ran the shared verification"), VerifiesAfterSeed >= 1);

			// Coarse verification failure must use the same rollback path as a Lower failure.
			Domain->bFailNextVerify = true;
			TValueOrError<FGraphDslResult, FGraphDslError> Write =
				Service->Write(*Domain, Fixture.Path, TEXT("(bind B (T))\n"), FString());
			if (TestTrue(TEXT("verify failure fails the write"), Write.HasError()))
			{
				TestTrue(TEXT("the hook's error surfaces"),
					Write.GetError().FormatForModel().Contains(TEXT("Injected verify failure.")));
			}
			TestEqual(TEXT("rolled back to the seeded node"), Fixture.Asset->Nodes.Num(), 1);
			// Both states contain one node, so verify the surviving identity as well as the count.
			TestTrue(TEXT("the survivor is the seeded node"),
				Fixture.Asset->Nodes.Num() == 1 && Fixture.Asset->Nodes[0].Name == TEXT("A"));
			TestTrue(TEXT("EndMutation(false) recorded"), Domain->CallLog.Contains(FString(TEXT("EndMutation(false)"))));

			// A granular edit runs the same verification as a complete Write.
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("read ok"), Read.IsValid()))
			{
				return;
			}
			const int32 VerifiesBeforeEdit = Domain->VerifyCount;
			TArray<FDslTextEdit> Edits;
			Edits.Add(FDslTextEdit{ TEXT(":v 1"), TEXT(":v 2"), false });
			TValueOrError<FGraphDslResult, FGraphDslError> Edit =
				Service->Edit(*Domain, Fixture.Path, Edits, Read.GetValue().Revision, FString());
			TestTrue(TEXT("edit ok"), Edit.IsValid());
			TestEqual(TEXT("the fast path ran the shared verification"), Domain->VerifyCount, VerifiesBeforeEdit + 1);
		});
	});

	Describe(TEXT("Warnings"), [this]()
	{
		It(TEXT("surfaces domain warnings from Lower on the write result"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceWarnings"));
			Domain->PendingWarnings = { TEXT("edge X->Y could not be wired") };
			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, Fixture.Path, TEXT("(bind A (T))\n"), FString());
			TestTrue(TEXT("write ok"), Write.IsValid());
			if (Write.IsValid())
			{
				TestEqual(TEXT("one warning surfaced"), Write.GetValue().Warnings.Num(), 1);
				if (Write.GetValue().Warnings.Num() == 1)
				{
					TestTrue(TEXT("warning text passed through"), Write.GetValue().Warnings[0].Contains(TEXT("could not be wired")));
				}
			}
		});

		It(TEXT("warns when a write's comment has no form below it to attach to"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceDanglingComment"));
			// A dangling comment is dropped with a warning rather than silently disappearing.
			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, 
				Fixture.Path, TEXT("(bind A (T)\n; orphaned label\n)\n"), FString());
			TestTrue(TEXT("write ok"), Write.IsValid());
			if (Write.IsValid())
			{
				TestEqual(TEXT("one warning"), Write.GetValue().Warnings.Num(), 1);
				if (Write.GetValue().Warnings.Num() == 1)
				{
					TestTrue(TEXT("names the dropped text"),
						Write.GetValue().Warnings[0].Contains(TEXT("orphaned label")));
					TestTrue(TEXT("says it was dropped"),
						Write.GetValue().Warnings[0].Contains(TEXT("was dropped")));
				}
			}
		});

		It(TEXT("surfaces a parse error on a write"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceParseWrite"));
			// An unterminated form must refuse with the parse kind and a line number, not lower garbage.
			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, 
				Fixture.Path, TEXT("(bind A (T)"), FString());
			if (!TestTrue(TEXT("write errored"), Write.HasError()))
			{
				return;
			}
			const FString Message = Write.GetError().FormatForModel();
			TestTrue(TEXT("kind renders as a parse error"), Message.StartsWith(TEXT("Parse error")));
			TestTrue(TEXT("carries the parse-failed code"),
				TestKit::HasErrorCode(Message, ErrorCodes::ParseFailed));
			TestTrue(TEXT("names a source line"), Message.Contains(TEXT("line ")));
		});

		It(TEXT("surfaces a parse error on an edit's patched document"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceParseEdit"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty())
			{
				return;
			}
			// Dropping one closer leaves the patched document unbalanced.
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1))"), TEXT(":value 1)"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			if (!TestTrue(TEXT("edit errored"), Edit.HasError()))
			{
				return;
			}
			const FString Message = Edit.GetError().FormatForModel();
			TestTrue(TEXT("kind renders as a parse error"), Message.StartsWith(TEXT("Parse error")));
			TestTrue(TEXT("carries the parse-failed code"),
				TestKit::HasErrorCode(Message, ErrorCodes::ParseFailed));
		});

		It(TEXT("warns on a dangling comment introduced by a fast-path edit"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditDangling"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty())
			{
				return;
			}
			// The value tweak stays granular; the trailing comment has no form below it.
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1))"), TEXT(":value 2))\n; orphan"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			if (!TestTrue(TEXT("edit ok"), Edit.IsValid()))
			{
				AddError(Edit.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("the value edit took the fast path"), Edit.GetValue().bUsedFastPath);
			bool bWarned = false;
			for (const FString& Warning : Edit.GetValue().Warnings)
			{
				bWarned |= Warning.Contains(TEXT("orphan")) && Warning.Contains(TEXT("was dropped"));
			}
			TestTrue(TEXT("the dropped comment warned on the fast path"), bWarned);
		});

		It(TEXT("warns on a dangling comment when the edit rebuilds"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditDanglingRebuild"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty())
			{
				return;
			}
			// A node-type change escalates to the full rebuild; the dropped comment must still warn.
			const TArray<FDslTextEdit> Edits = {
				{ TEXT("(Source"), TEXT("(Other"), false },
				{ TEXT(":value 1))"), TEXT(":value 1))\n; orphan"), false },
			};
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			if (!TestTrue(TEXT("edit ok"), Edit.IsValid()))
			{
				AddError(Edit.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("the type change escalated"), Edit.GetValue().bUsedFastPath);
			if (!TestTrue(TEXT("warnings present"), Edit.GetValue().Warnings.Num() >= 1))
			{
				return;
			}
			TestTrue(TEXT("the escalation is announced first"),
				Edit.GetValue().Warnings[0].Contains(TEXT("edit took the full-rebuild path")));
			bool bWarned = false;
			for (const FString& Warning : Edit.GetValue().Warnings)
			{
				bWarned |= Warning.Contains(TEXT("orphan")) && Warning.Contains(TEXT("was dropped"));
			}
			TestTrue(TEXT("the dropped comment warned on the rebuild path"), bWarned);
		});

		It(TEXT("drains granular-op warnings onto a fast-path edit result"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceOpWarnings"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// Successful granular operations drain their accumulated warnings into the result.
			Domain->PendingOpWarnings = { TEXT("Connect inserted a conversion node") };
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			TestTrue(TEXT("edit ok"), Edit.IsValid());
			if (!Edit.IsValid())
			{
				AddError(Edit.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("used fast path"), Edit.GetValue().bUsedFastPath);
			TestTrue(TEXT("TakeMutationWarnings ran"), Domain->CallLog.Contains(FString(TEXT("TakeMutationWarnings"))));
			TestEqual(TEXT("one op warning surfaced"), Edit.GetValue().Warnings.Num(), 1);
			if (Edit.GetValue().Warnings.Num() == 1)
			{
				TestTrue(TEXT("op warning text passed through"), Edit.GetValue().Warnings[0].Contains(TEXT("conversion node")));
			}
		});

		It(TEXT("an escalated edit returns both the Lower warnings and the accumulated op warnings"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEscalateWarnings"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// Escalation preserves warnings from both attempted granular operations and full Lower.
			Domain->bGranularOpsNotImplemented = true;
			Domain->PendingWarnings = { TEXT("re-lower warning") };
			Domain->PendingOpWarnings = { TEXT("op warning") };
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			TestTrue(TEXT("edit ok"), Edit.IsValid());
			if (!Edit.IsValid())
			{
				AddError(Edit.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("escalated (no fast path)"), Edit.GetValue().bUsedFastPath);
			TestTrue(TEXT("Lower ran during escalation"), Domain->CallLog.Contains(FString(TEXT("Lower"))));
			TestTrue(TEXT("carries the re-lower warning"), Edit.GetValue().Warnings.Contains(FString(TEXT("re-lower warning"))));
			TestTrue(TEXT("carries the op warning"), Edit.GetValue().Warnings.Contains(FString(TEXT("op warning"))));
			// The first warning explains why the edit required a full rebuild.
			TestTrue(TEXT("names the full-rebuild path first"),
				Edit.GetValue().Warnings.Num() > 0 && Edit.GetValue().Warnings[0].Contains(TEXT("full-rebuild path")));
		});

		It(TEXT("a failed edit returns no warnings"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceFailWarnings"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// Failed edits discard warnings accumulated by rolled-back operations.
			Domain->bFailNextSetValue = true;
			Domain->PendingOpWarnings = { TEXT("should be discarded") };
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			TestTrue(TEXT("edit failed"), Edit.HasError());
			TestFalse(TEXT("TakeMutationWarnings did not run"), Domain->CallLog.Contains(FString(TEXT("TakeMutationWarnings"))));
		});

		It(TEXT("a coarse write never drains the op-warning buffer"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceCoarseNoDrain"));
			Domain->PendingOpWarnings = { TEXT("granular-only warning") };
			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			TestTrue(TEXT("write ok"), Write.IsValid());
			if (!Write.IsValid()) { return; }
			TestFalse(TEXT("TakeMutationWarnings did not run"), Domain->CallLog.Contains(FString(TEXT("TakeMutationWarnings"))));
			TestFalse(TEXT("op warning not on the write result"), Write.GetValue().Warnings.Contains(FString(TEXT("granular-only warning"))));
		});
	});

	Describe(TEXT("ClearValueContract"), [this]()
	{
		It(TEXT("clearing a key on an unknown node id fails; clearing a missing key succeeds"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceClearContract"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());

			// Direct calls cover idempotence; the planner clears only keys present in the baseline.
			FGraphDslError Error;
			const FGraphDslOpContext OpCtx{ FString(), FString(), FString() }; // whole-asset, headless domain: no entry
			TestEqual(TEXT("unknown node id is Failed"),
				Domain->ClearValue(Fixture.Asset, OpCtx, TEXT("testid_Nope"), TEXT("value"), Error),
				EGraphDslOpResult::Failed);
			TestEqual(TEXT("missing key is an idempotent success"),
				Domain->ClearValue(Fixture.Asset, OpCtx, TEXT("testid_A"), TEXT("never_set"), Error),
				EGraphDslOpResult::Succeeded);
			TestEqual(TEXT("present key clears"),
				Domain->ClearValue(Fixture.Asset, OpCtx, TEXT("testid_A"), TEXT("value"), Error),
				EGraphDslOpResult::Succeeded);
			TestEqual(TEXT("value removed from the node"), Fixture.Asset->Nodes[0].Values.Num(), 0);
		});
	});

	Describe(TEXT("Sessions"), [this]()
	{
		It(TEXT("a successful write records a fresh session and invalidates old ones"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceSession"));
			// Read at both the empty scope and a named scope so the write must invalidate both.
			Service->Read(*Domain, Fixture.Path, FString(), false);
			Service->Read(*Domain, Fixture.Path, TEXT("SubGraph"), false);
			TestNotNull(TEXT("empty-scope session after read"), Service->GetSessionManager().Find(Fixture.Path, FString(), Domain->GetInfo().DomainName));
			TestNotNull(TEXT("scoped session after read"), Service->GetSessionManager().Find(Fixture.Path, TEXT("SubGraph"), Domain->GetInfo().DomainName));

			TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, Fixture.Path, TEXT("(bind A (T))\n"), FString());
			TestTrue(TEXT("write ok"), Write.IsValid());
			// Any write invalidates every session for the asset, regardless of scope.
			TestNull(TEXT("scoped session invalidated by write"), Service->GetSessionManager().Find(Fixture.Path, TEXT("SubGraph"), Domain->GetInfo().DomainName));

			const FGraphDslSession* Session = Service->GetSessionManager().Find(Fixture.Path, FString(), Domain->GetInfo().DomainName);
			TestNotNull(TEXT("fresh session after write"), Session);
			if (Session && Write.IsValid())
			{
				TestEqual(TEXT("session revision matches write"), Session->RevisionToken, Write.GetValue().Revision);
			}
		});
	});

	Describe(TEXT("Edit"), [this]()
	{
		It(TEXT("applies staged edits then re-lowers"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEdit"));
			// Seed with a write, then read to establish the baseline the edit anchors to.
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, FString(), false);
			TestTrue(TEXT("read ok"), Read.IsValid());
			if (!Read.IsValid())
			{
				return;
			}

			// Change the value literal 1 -> 42 by exact-string edit.
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Read.GetValue().Revision);
			TestTrue(TEXT("edit ok"), Edit.IsValid());
			if (!Edit.IsValid())
			{
				AddError(Edit.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("new value present"), Edit.GetValue().Dsl.Contains(TEXT(":value 42")));
			// A literal keyword change is a SetValue delta, so the edit takes the granular fast path.
			TestTrue(TEXT("used fast path for a literal tweak"), Edit.GetValue().bUsedFastPath);
		});

		It(TEXT("errors when the asset was never read"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditNoRead"));
			const TArray<FDslTextEdit> Edits = { { TEXT("a"), TEXT("b"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, TEXT("deadbeef"));
			TestTrue(TEXT("errored"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("keys sessions by the resolved asset path, not the caller's spelling"), [this]()
		{
			// Canonical asset paths prevent variant casing from leaving a stale session alive.
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceCaseKey"));
			const FString VariantPath = Fixture.Path.ToUpper();

			const FString Revision = SeedAndRead(VariantPath, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// A write through the canonical path must invalidate the variant-cased read's session.
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 2))\n"), FString());

			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, VariantPath, Edits, Revision, FString());
			TestTrue(TEXT("stale"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("errors with a stale revision token"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditStale"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			Service->Read(*Domain, Fixture.Path, FString(), false);
			// Pass a wrong revision token; the caller-token check refuses it.
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 2"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, TEXT("0000000000"));
			TestTrue(TEXT("errored"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("rejects an empty revision token"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditEmptyRev"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			Service->Read(*Domain, Fixture.Path, FString(), false);
			// An empty revision cannot identify the Read on which the edit is based.
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 2"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, FString());
			TestTrue(TEXT("errored"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("reports stale when the asset changed behind the session"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditExternal"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, FString(), false);
			TestTrue(TEXT("read ok"), Read.IsValid());
			if (!Read.IsValid())
			{
				return;
			}

			// A direct asset mutation must invalidate the recorded change counter.
			Fixture.Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Sneaky"), TEXT("T")));
			++Fixture.Asset->ChangeCounter;

			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 2"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Read.GetValue().Revision);
			TestTrue(TEXT("errored"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("detects external changes via re-raise hash when the domain has no change counter"), [this]()
		{
			// A zero change counter selects hash-based staleness detection for the entire session.
			Domain->bReportNoChangeCounter = true;

			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditNoCounter"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, FString(), false);
			TestTrue(TEXT("read ok"), Read.IsValid());
			if (!Read.IsValid())
			{
				return;
			}

			// An unchanged asset must reproduce the baseline hash.
			const TArray<FDslTextEdit> NoOpEdits = { { TEXT(":value 1"), TEXT(":value 1"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> NoOpEdit = Service->Edit(*Domain, Fixture.Path, NoOpEdits, Read.GetValue().Revision);
			TestTrue(TEXT("no-op edit ok on unmutated asset"), NoOpEdit.IsValid());
			if (!NoOpEdit.IsValid())
			{
				AddError(NoOpEdit.GetError().FormatForModel());
				return;
			}

			// With counters disabled, direct mutation must be detected by the raised-form hash.
			TValueOrError<FGraphDslResult, FGraphDslError> Read2 = Service->Read(*Domain, Fixture.Path, FString(), false);
			TestTrue(TEXT("second read ok"), Read2.IsValid());
			if (!Read2.IsValid())
			{
				return;
			}

			// Mutate the raised node array without updating the service or change counter.
			Fixture.Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Sneaky"), TEXT("T")));

			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 2"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Read2.GetValue().Revision);
			TestTrue(TEXT("errored"), Edit.HasError());
			if (Edit.HasError())
			{
				TestTrue(TEXT("stale-revision kind"), Edit.GetError().Kind == EGraphDslErrorKind::StaleRevision);
			}
		});

		It(TEXT("round-trips an edit anchored to a scoped read"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceEditScoped"));
			const FString ScopeName = TEXT("SubGraph");
			// Sessions are keyed by scope even when the domain ignores it.
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 7))\n"), ScopeName);
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, ScopeName, false);
			TestTrue(TEXT("scoped read ok"), Read.IsValid());
			if (!Read.IsValid())
			{
				return;
			}

			const TArray<FDslTextEdit> Edits = { { TEXT(":value 7"), TEXT(":value 99"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Read.GetValue().Revision, ScopeName);
			TestTrue(TEXT("scoped edit ok"), Edit.IsValid());
			if (Edit.IsValid())
			{
				TestTrue(TEXT("new value present"), Edit.GetValue().Dsl.Contains(TEXT(":value 99")));
			}
			else
			{
				AddError(Edit.GetError().FormatForModel());
			}
		});

		It(TEXT("matches quoted and plain scope spellings to one session"), [this]()
		{
			// Sessions key on the canonical quoted spelling, so a name with '/' stays addressable.
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceScopeCanonical"));
			Service->Write(*Domain, Fixture.Path, TEXT("(bind A (Source :value 7))\n"), TEXT("My Graph"));
			TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, Fixture.Path, TEXT("`My Graph`"), false);
			TestTrue(TEXT("quoted-scope read ok"), Read.IsValid());
			if (!Read.IsValid())
			{
				return;
			}
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 7"), TEXT(":value 99"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Read.GetValue().Revision, TEXT("My Graph"));
			TestTrue(TEXT("plain-scope edit finds the quoted read's session"), Edit.IsValid());
			if (!Edit.IsValid())
			{
				AddError(Edit.GetError().FormatForModel());
			}
			// Backtick quoting does not hide a control character from scope validation.
			TValueOrError<FGraphDslResult, FGraphDslError> Bad = Service->Read(*Domain, Fixture.Path, TEXT("A\x01B"), false);
			TestTrue(TEXT("a control character in a segment is refused"), Bad.HasError());
		});

		It(TEXT("rolls back a granular fast-path edit when the verification Raise fails"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceFastRaiseRollback"));
			// Seed and read so an edit anchors. The baseline node value is 1.
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// Failure of the post-edit Raise must roll back an applied granular operation.
			Domain->CallLog.Reset();
			Domain->bFailNextRaise = true;
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			TestTrue(TEXT("edit failed"), Edit.HasError());

			// SetValue in the call log proves rollback occurred after the granular mutation.
			TestTrue(TEXT("SetValue ran on the fast path"), Domain->CallLog.Contains(FString(TEXT("SetValue(testid_A.value)"))));

			// The transaction must restore A's original value.
			TestEqual(TEXT("one node"), Fixture.Asset->Nodes.Num(), 1);
			if (Fixture.Asset->Nodes.Num() == 1 && Fixture.Asset->Nodes[0].Values.Num() == 1)
			{
				TestEqual(TEXT("value rolled back to 1"), Fixture.Asset->Nodes[0].Values[0].ValueText, FString(TEXT("1")));
			}
		});

		It(TEXT("wraps a Failed granular op with the bind name and source line"), [this]()
		{
			if (!RequireEditor())
			{
				return;
			}
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceFailedOpContext"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT("(bind A (Source :value 1))\n"));
			if (Revision.IsEmpty()) { return; }

			// Granular failures identify both the failed operation and its bind.
			Domain->bFailNextSetValue = true;
			const TArray<FDslTextEdit> Edits = { { TEXT(":value 1"), TEXT(":value 42"), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Edit = Service->Edit(*Domain, Fixture.Path, Edits, Revision);
			TestTrue(TEXT("edit failed"), Edit.HasError());
			if (Edit.HasError())
			{
				const FString Msg = Edit.GetError().FormatForModel();
				TestTrue(TEXT("message names the fast-path op"), Msg.Contains(TEXT("fast-path SetValue")));
				TestTrue(TEXT("message names the bind"), Msg.Contains(TEXT("'A'")));
			}
		});
	});

	Describe(TEXT("Tombstones"), [this]()
	{
		// Tombstone extraction is service-owned and independent of domain deletion.
		auto Extract = [](const TCHAR* Dsl, TArray<FDslForm>& OutForms,
			TArray<FGraphDslTombstone>& OutTombstones, FGraphDslError& OutError) -> bool
		{
			FGraphDslDomainInfo Info;
			Info.ContainerHeads = { TEXT("event"), TEXT("fn") };
			TValueOrError<TArray<FDslForm>, FDslParseError> Parsed = FDslParser::Parse(Dsl);
			OutForms = Parsed.StealValue();
			return ExtractTombstones(OutForms, Info, OutTombstones, OutError);
		};

		It(TEXT("extracts an exact tombstone and leaves the rest of the document"), [this, Extract]()
		{
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestTrue(TEXT("ok"), Extract(TEXT("(event Foo :!delete)\n(event Bar (Do))\n"), Forms, Tombstones, Error));
			if (TestEqual(TEXT("one tombstone"), Tombstones.Num(), 1))
			{
				TestEqual(TEXT("head"), Tombstones[0].Head, FString(TEXT("event")));
				TestEqual(TEXT("name"), Tombstones[0].Name, FString(TEXT("Foo")));
			}
			TestEqual(TEXT("the real entry stays"), Forms.Num(), 1);
		});

		It(TEXT("folds head case to the declared spelling"), [this, Extract]()
		{
			// Head matching folds case, but tombstones retain the domain's declared spelling.
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestTrue(TEXT("ok"), Extract(TEXT("(EVENT Foo :!delete)\n"), Forms, Tombstones, Error));
			if (TestEqual(TEXT("one tombstone"), Tombstones.Num(), 1))
			{
				TestEqual(TEXT("canonical head"), Tombstones[0].Head, FString(TEXT("event")));
			}
		});

		It(TEXT("rejects a tombstone carrying a body"), [this, Extract]()
		{
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestFalse(TEXT("errored"), Extract(TEXT("(event Foo :!delete (Do))\n"), Forms, Tombstones, Error));
			TestTrue(TEXT("states the exact shape"), Error.FormatForModel().Contains(TEXT("exactly (event Name :!delete)")));
		});

		It(TEXT("rejects defining and deleting one entry in a document"), [this, Extract]()
		{
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestFalse(TEXT("errored"), Extract(TEXT("(event Foo (Do))\n(event Foo :!delete)\n"), Forms, Tombstones, Error));
			TestTrue(TEXT("states the contradiction"), Error.FormatForModel().Contains(TEXT("cannot both appear")));

			// Entry names compare without case to prevent delete-and-recreate ambiguity.
			TArray<FDslForm> VariantForms;
			TArray<FGraphDslTombstone> VariantTombstones;
			FGraphDslError VariantError;
			TestFalse(TEXT("case-variant errored"),
				Extract(TEXT("(event Foo (Do))\n(event foo :!delete)\n"), VariantForms, VariantTombstones, VariantError));
		});

		It(TEXT("rejects a bare top-level :!delete token"), [this, Extract]()
		{
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestFalse(TEXT("errored"), Extract(TEXT(":!delete\n"), Forms, Tombstones, Error));
			TestTrue(TEXT("points at the top-level spelling"), Error.FormatForModel().Contains(TEXT("at top level")));
		});

		It(TEXT("rejects a stray :!delete below the top level"), [this, Extract]()
		{
			// Service-owned :!delete is valid only on an exact top-level tombstone.
			TArray<FDslForm> Forms;
			TArray<FGraphDslTombstone> Tombstones;
			FGraphDslError Error;
			TestFalse(TEXT("errored"), Extract(TEXT("(event Foo (bind a (Do :!delete x)))\n"), Forms, Tombstones, Error));
			TestTrue(TEXT("points at the top-level spelling"), Error.FormatForModel().Contains(TEXT("at top level")));
		});
	});

	Describe(TEXT("Docs"), [this]()
	{
		// Common and dialect documentation are composed explicitly outside FGraphDslService.
		It(TEXT("the common grammar carries no dialect section"), [this]()
		{
			const FString& Common = GetCommonGrammarDocs();
			TestTrue(TEXT("has common grammar"), Common.Contains(TEXT("common grammar")));
			TestFalse(TEXT("carries no dialect section"), Common.Contains(TEXT("Dialect:")));
		});

		It(TEXT("a domain's dialect docs do not repeat the common grammar"), [this]()
		{
			const FString Dialect = DialectDocsFor(*Domain);
			TestTrue(TEXT("has the dialect header"), Dialect.Contains(TEXT("Dialect: TestGraph")));
			TestFalse(TEXT("does not repeat the common grammar"), Dialect.Contains(TEXT("common grammar")));
		});
	});

	Describe(TEXT("NodeSchema"), [this]()
	{
		It(TEXT("renders one node type through the supplied domain"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceNodeSchema"));
			TValueOrError<FString, FGraphDslError> Schema = Service->NodeSchema(*Domain, Fixture.Path, TEXT("X"));
			TestTrue(TEXT("schema ok"), Schema.IsValid());
			if (Schema.IsValid())
			{
				TestTrue(TEXT("names the type"), Schema.GetValue().StartsWith(TEXT("(node `X`"), ESearchCase::CaseSensitive));
				TestTrue(TEXT("carries the determining keys"), Schema.GetValue().Contains(TEXT("(determines `mode`)"), ESearchCase::CaseSensitive));
			}
		});

		It(TEXT("accepts a node type copied verbatim from DSL text, backticks included"), [this]()
		{
			// A call head copied from DSL output includes its backticks.
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceNodeSchemaBacktick"));
			TValueOrError<FString, FGraphDslError> Bare = Service->NodeSchema(*Domain, Fixture.Path, TEXT("X"));
			TValueOrError<FString, FGraphDslError> Quoted = Service->NodeSchema(*Domain, Fixture.Path, TEXT("`X`"));
			TestTrue(TEXT("bare spelling ok"), Bare.IsValid());
			TestTrue(TEXT("quoted spelling ok"), Quoted.IsValid());
			if (Bare.IsValid() && Quoted.IsValid())
			{
				TestEqual(TEXT("both spellings resolve to the same schema"), Bare.GetValue(), Quoted.GetValue());
			}
		});

		It(TEXT("refuses an empty node type"), [this]()
		{
			ServiceTest::FServiceTestAsset Fixture(TEXT("/Temp/GraphDslServiceNodeSchemaEmpty"));
			TValueOrError<FString, FGraphDslError> Schema = Service->NodeSchema(*Domain, Fixture.Path, FString());
			TestTrue(TEXT("errored"), Schema.HasError());
			if (Schema.HasError())
			{
				TestTrue(TEXT("bad-args kind"), Schema.GetError().Kind == EGraphDslErrorKind::BadArgs);
				TestTrue(TEXT("carries the missing-node-type code"),
					TestKit::HasErrorCode(Schema.GetError().FormatForModel(), ErrorCodes::MissingNodeType));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
