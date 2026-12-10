// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Fidelity cases for ordered pin growth, occupied inputs, and IDs replaced by full rebuilds.

#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace TestDomainFidelityTest
{
	// Second domain for verifying that one service instance handles multiple asset types.
	class FSecondTestGraphDslDomain : public IGraphDslDomain
	{
	public:
		FSecondTestGraphDslDomain()
		{
			Info.DomainName = FName(TEXT("SecondTestDomain"));
			Info.AssetClasses = { UGraphDslSecondTestAsset::StaticClass() };
			Info.Vocabulary = { TEXT("Tag") };
			Info.DialectDocs = TEXT("Second test domain: (bind Name (Tag :text \"...\")) - a flat list of tagged strings, no edges.");
			/** A flat list needs no layout. Position injection would violate Lower's fixed three-item
			 * bind shape. */
			Info.bDomainOwnsLayout = true;
		}

		virtual const FGraphDslDomainInfo& GetInfo() const override { return Info; }

		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override
		{
			UGraphDslSecondTestAsset* TestAsset = Cast<UGraphDslSecondTestAsset>(Asset);
			if (!TestAsset)
			{
				OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Raise: bad asset."));
				return false;
			}
			int32 Index = 0;
			for (const FString& TagValue : TestAsset->Tags)
			{
				OutForms.Add(FDslForm::MakeList({
					FDslForm::MakeSymbol(TEXT("bind")),
					FDslForm::MakeSymbol(FString::Printf(TEXT("Tag%d"), Index)),
					FDslForm::MakeList({
						FDslForm::MakeSymbol(TEXT("Tag")),
						FDslForm::MakeSymbol(TEXT(":text")),
						FDslForm::MakeString(TagValue),
					}),
				}));
				++Index;
			}
			return true;
		}

		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) override
		{
			UGraphDslSecondTestAsset* TestAsset = Cast<UGraphDslSecondTestAsset>(Asset);
			if (!TestAsset)
			{
				OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Lower: bad asset."));
				return false;
			}
			TArray<FString> NewTags;
			for (const FDslForm& Form : Forms)
			{
				const bool bMalformedBind = !Form.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
					|| Form.Items.Num() != 3 || Form.Items[2].Kind != EDslFormKind::List;
				if (bMalformedBind)
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
						TEXT("Lower: expected (bind Name (Tag :text \"...\"))."), FString(), Form.Line);
					return false;
				}
				const FDslForm& NodeForm = Form.Items[2];
				const bool bMalformedTag = !NodeForm.Head().Equals(TEXT("Tag"), ESearchCase::CaseSensitive)
					|| NodeForm.Items.Num() != 3 || !NodeForm.Items[1].IsKeyword()
					|| !NodeForm.Items[1].KeywordBody().Equals(TEXT("text"), ESearchCase::CaseSensitive)
					|| NodeForm.Items[2].Kind != EDslFormKind::String;
				if (bMalformedTag)
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
						TEXT("Lower: expected (Tag :text \"...\")."), FString(), Form.Line);
					return false;
				}
				NewTags.Add(NodeForm.Items[2].StringValue);
			}
			TestAsset->Modify();
			TestAsset->Tags = MoveTemp(NewTags);
			return true;
		}

	private:
		FGraphDslDomainInfo Info;
	};
}

BEGIN_DEFINE_SPEC(FGraphDslTestDomainFidelitySpec, "GraphDsl.TestDomain.Fidelity", GraphDslTest::Flags)
	auto RequireEditor() -> bool
	{
		if (GEditor == nullptr)
		{
			AddWarning(TEXT("No GEditor; skipping."));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FGraphDslTestDomainFidelitySpec)

void FGraphDslTestDomainFidelitySpec::Define()
{
	Describe(TEXT("GrowingSink"), [this]()
	{
		It(TEXT("fills pins in order, one connect at a time"), [this]()
		{
			if (!RequireEditor()) { return; }
			FGraphDslService Service;
			FTestGraphDslDomain Domain;
			TestKit::TGraphDslAssetFixture<UGraphDslTestAsset> Asset(TEXT("/Temp/GrowingSinkOrder"));
			const FString Baseline = TEXT("(bind A (Source))\n(bind B (Source))\n(bind G (GrowingSink :In1 A))\n");

			TValueOrError<FGraphDslResult, FGraphDslError> W = Service.Write(Domain, Asset.Path, Baseline, FString());
			TestTrue(TEXT("baseline writes"), W.HasValue());

			TValueOrError<FGraphDslResult, FGraphDslError> R = Service.Read(Domain, Asset.Path, FString(), false);
			TestTrue(TEXT("baseline reads"), R.HasValue());
			if (!R.HasValue()) { return; }

			// Replace the canonical document wholesale; Edit reparses the non-canonical replacement.
			const TArray<FDslTextEdit> GrowEdits = { { R.GetValue().Dsl, Baseline.Replace(
				TEXT("(bind G (GrowingSink :In1 A))"), TEXT("(bind G (GrowingSink :In1 A :In2 B))")), false } };
			TValueOrError<FGraphDslResult, FGraphDslError> Grown = Service.Edit(Domain, Asset.Path, GrowEdits, R.GetValue().Revision, FString());
			TestTrue(TEXT("growing In2 after In1 succeeds"), Grown.HasValue());
		});

		It(TEXT("rejects an out-of-order, duplicate, or nonexistent pin"), [this]()
		{
			if (!RequireEditor()) { return; }
			FGraphDslService Service;
			FTestGraphDslDomain Domain;
			TestKit::TGraphDslAssetFixture<UGraphDslTestAsset> Asset(TEXT("/Temp/GrowingSinkRejections"));
			/** In1 starts with two wire-spelled sources so adding another source reaches the incremental
			 * Connect occupancy check. Changing from a bare reference to a wire list would rebuild before
			 * Connect runs. */
			const FString Baseline = TEXT("(bind A (Source))\n(bind B (Source))\n(bind C (Source))\n(bind G (GrowingSink :In1 (wire A B)))\n");

			TValueOrError<FGraphDslResult, FGraphDslError> W = Service.Write(Domain, Asset.Path, Baseline, FString());
			TestTrue(TEXT("baseline writes"), W.HasValue());
			TValueOrError<FGraphDslResult, FGraphDslError> R = Service.Read(Domain, Asset.Path, FString(), false);
			TestTrue(TEXT("baseline reads"), R.HasValue());
			if (!R.HasValue()) { return; }
			const FString CanonicalBaseline = R.GetValue().Dsl;
			const FString Revision = R.GetValue().Revision;

			auto TryEdit = [&](const TCHAR* NewInner) -> TValueOrError<FGraphDslResult, FGraphDslError>
			{
				const FString NewDoc = Baseline.Replace(TEXT("(bind G (GrowingSink :In1 (wire A B)))"), NewInner);
				const TArray<FDslTextEdit> Edits = { { CanonicalBaseline, NewDoc, false } };
				return Service.Edit(Domain, Asset.Path, Edits, Revision, FString());
			};

			TestTrue(TEXT("skipping In2 to grow In3 fails"),
				TryEdit(TEXT("(bind G (GrowingSink :In1 (wire A B) :In3 C))")).HasError());
			// Adding C to the occupied In1 produces an incremental Connect that the node must reject.
			TestTrue(TEXT("fanning a third source into the already-occupied In1 fails"),
				TryEdit(TEXT("(bind G (GrowingSink :In1 (wire A B C)))")).HasError());
			TestTrue(TEXT("a pin GrowingSink never declares fails"),
				TryEdit(TEXT("(bind G (GrowingSink :In1 (wire A B) :Extra C))")).HasError());

			// None of the rejected edits may have partially applied.
			TValueOrError<FGraphDslResult, FGraphDslError> AfterR = Service.Read(Domain, Asset.Path, FString(), false);
			TestTrue(TEXT("still reads"), AfterR.HasValue());
			if (AfterR.HasValue())
			{
				TestEqual(TEXT("graph unchanged by the failed edits"), AfterR.GetValue().Dsl, CanonicalBaseline);
			}
		});
	});

	Describe(TEXT("ConformanceSuite"), [this]()
	{
		TestKit::TDialectConformance<UGraphDslTestAsset> Conformance;
		// The cases run after this Describe block returns, so they need a domain that outlives it.
		Conformance.Domain = &FTestGraphDslDomain::Get();
		Conformance.bExpectChangeCounter = true;
		Conformance.RoundTripCases = {
			{ TEXT("a canonical two-bind document"), TEXT("(bind A\n  (Source :value 1))\n\n(bind B\n  (Sink :in A))\n") },
			{ TEXT("a boxed document with a trailing note"), TEXT("; grp\n(bind C\n  (Source :value 1))\n\n(bind D\n  (Filter :in C)) ; note\n") },
		};
		Conformance.EditCases = {
			{ TEXT("a value edit"), TEXT("(bind A (Source :value 1))\n(bind B (Sink :in A))\n"),
				{ { TEXT(":value 1"), TEXT(":value 9") } } },
		};
		Conformance.Register(*this);
	});

	Describe(TEXT("TwoDomains"), [this]()
	{
		It(TEXT("two domains each read and write their own asset through one service"), [this]()
		{
			if (!RequireEditor()) { return; }
			FTestGraphDslDomain FirstDomain;
			TestDomainFidelityTest::FSecondTestGraphDslDomain SecondDomain;

			TestKit::TGraphDslAssetFixture<UGraphDslTestAsset> FirstAsset(TEXT("/Temp/TwoDomainsFirst"));
			TestKit::TGraphDslAssetFixture<UGraphDslSecondTestAsset> SecondAsset(TEXT("/Temp/TwoDomainsSecond"));

			// Interleaving verifies that each call uses its supplied domain.
			TValueOrError<FGraphDslResult, FGraphDslError> W1 = FGraphDslService::Get().Write(
				FirstDomain, FirstAsset.Path, TEXT("(bind A (Source))\n"), FString());
			TValueOrError<FGraphDslResult, FGraphDslError> W2 = FGraphDslService::Get().Write(
				SecondDomain, SecondAsset.Path, TEXT("(bind T0 (Tag :text \"hello\"))\n(bind T1 (Tag :text \"world\"))\n"), FString());
			TValueOrError<FGraphDslResult, FGraphDslError> R1 = FGraphDslService::Get().Read(FirstDomain, FirstAsset.Path, FString(), false);
			TValueOrError<FGraphDslResult, FGraphDslError> R2 = FGraphDslService::Get().Read(SecondDomain, SecondAsset.Path, FString(), false);

			TestTrue(TEXT("first domain writes"), W1.HasValue());
			TestTrue(TEXT("second domain writes"), W2.HasValue());
			TestTrue(TEXT("first domain reads back"), R1.HasValue() && R1.GetValue().Dsl.Contains(TEXT("Source")));
			TestTrue(TEXT("second domain reads back"), R2.HasValue() && R2.GetValue().Dsl.Contains(TEXT("hello")));
			TestEqual(TEXT("second domain's asset actually holds both tags"), SecondAsset.Asset->Tags.Num(), 2);
		});
	});

	Describe(TEXT("IdChurn"), [this]()
	{
		It(TEXT("mints a fresh id on every full Lower instead of the stable name-derived default"), [this]()
		{
			if (!RequireEditor()) { return; }
			FGraphDslService Service;
			FTestGraphDslDomain Domain;
			Domain.bChurnIdsOnLower = true;
			TestKit::TGraphDslAssetFixture<UGraphDslTestAsset> Asset(TEXT("/Temp/IdChurn"));

			TValueOrError<FGraphDslResult, FGraphDslError> W1 = Service.Write(Domain, Asset.Path, TEXT("(bind A (Source))\n"), FString());
			TestTrue(TEXT("first write succeeds"), W1.HasValue());
			TestTrue(TEXT("id is not the stable default"),
				Asset.Asset->Nodes.Num() == 1 && Asset.Asset->Nodes[0].Id != UGraphDslTestAsset::MakeInternalNodeId(TEXT("A")));
			const FString FirstId = Asset.Asset->Nodes.Num() == 1 ? Asset.Asset->Nodes[0].Id : FString();

			// A second full rebuild must assign a new ID before the follow-up incremental edit. A write with a session plans incrementally.
			Service.GetSessionManager().InvalidateAsset(Asset.Asset->GetPathName());
			TValueOrError<FGraphDslResult, FGraphDslError> W2 = Service.Write(Domain, Asset.Path, TEXT("(bind A (Source :value 1))\n"), FString());
			TestTrue(TEXT("second write succeeds"), W2.HasValue());
			TestTrue(TEXT("id churned"),
				Asset.Asset->Nodes.Num() == 1 && Asset.Asset->Nodes[0].Id != FirstId && !FirstId.IsEmpty());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
