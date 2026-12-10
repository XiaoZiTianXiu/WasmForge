// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "GraphDsl/GraphDslDomainBase.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslDomainBaseSpec, "GraphDsl.Core.DomainBase", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslDomainBaseSpec)

void FGraphDslDomainBaseSpec::Define()
{
	/** Domain conformance suites cover the mutation-state lifecycle end to end. These tests cover
	 * the standalone helper behavior directly. */

	Describe(TEXT("UnresolvedId"), [this]()
	{
		It(TEXT("renders each declared policy's verdict"), [this]()
		{
			FGraphDslError Error;
			TestTrue(TEXT("Escalate is NotImplemented"),
				Granular::UnresolvedId(Granular::EUnresolvedIdPolicy::Escalate, TEXT("id"), Error)
					== EGraphDslOpResult::NotImplemented);
			TestTrue(TEXT("no error filled on escalation"), Error.Items.IsEmpty());

			TestTrue(TEXT("FailStale is Failed"),
				Granular::UnresolvedId(Granular::EUnresolvedIdPolicy::FailStale, TEXT("some_id"), Error)
					== EGraphDslOpResult::Failed);
			TestTrue(TEXT("the canonical stale-baseline error"),
				Error.FormatForModel().Contains(TEXT("no node with id 'some_id'"), ESearchCase::CaseSensitive));
		});
	});

	Describe(TEXT("WriteCheckingShape"), [this]()
	{
		It(TEXT("succeeds on a shape-preserving write and escalates on a reshape"), [this]()
		{
			TArray<FString> Shape = { TEXT("In"), TEXT("Out") };
			int32 Value = 0;
			const EGraphDslOpResult Kept = Granular::WriteCheckingShape<TArray<FString>>(
				[&]() { return Shape; },
				[&]() { Value = 7; return true; });
			TestTrue(TEXT("shape kept succeeds"), Kept == EGraphDslOpResult::Succeeded);
			TestEqual(TEXT("the write ran"), Value, 7);

			const EGraphDslOpResult Reshaped = Granular::WriteCheckingShape<TArray<FString>>(
				[&]() { return Shape; },
				[&]() { Shape.Add(TEXT("Grown")); return true; });
			TestTrue(TEXT("reshape escalates"), Reshaped == EGraphDslOpResult::NotImplemented);

			const EGraphDslOpResult Refused = Granular::WriteCheckingShape<TArray<FString>>(
				[&]() { return Shape; },
				[&]() { return false; });
			TestTrue(TEXT("a refused write escalates"), Refused == EGraphDslOpResult::NotImplemented);
		});

		It(TEXT("takes the dialect's own comparison"), [this]()
		{
			/** FString's default == folds case; a dialect whose shape identity is case-sensitive
			 * passes its own comparer (the Blueprint pin-name compare). */
			TArray<FString> Shape = { TEXT("then") };
			const EGraphDslOpResult CaseFlip = Granular::WriteCheckingShape<TArray<FString>>(
				[&]() { return Shape; },
				[](const TArray<FString>& A, const TArray<FString>& B)
				{
					return A.Num() == B.Num() && (A.Num() == 0 || A[0].Equals(B[0], ESearchCase::CaseSensitive));
				},
				[&]() { Shape[0] = TEXT("Then"); return true; });
			TestTrue(TEXT("a case-only reshape escalates under the sensitive comparer"),
				CaseFlip == EGraphDslOpResult::NotImplemented);
		});
	});

	Describe(TEXT("StampNodeId"), [this]()
	{
		It(TEXT("stamps the node's object path"), [this]()
		{
			// A concrete transient object (UObject itself is abstract to NewObject).
			UObject* Node = NewObject<UGraphDslTestAsset>(GetTransientPackage(), NAME_None, RF_Transient);
			FDslForm Bind = FDslForm::MakeList({ FDslForm::MakeSymbol(TEXT("bind")) });
			StampNodeId(Bind, *Node);
			TestEqual(TEXT("object path"), Bind.InternalNodeId, Node->GetPathName());
		});
	});

	Describe(TEXT("ScopedOpCleanup"), [this]()
	{
		It(TEXT("undoes on escape and not after Dismiss"), [this]()
		{
			int32 UndoCount = 0;
			{
				Granular::FScopedOpCleanup Cleanup([&]() { ++UndoCount; });
			}
			TestEqual(TEXT("undone on scope exit"), UndoCount, 1);
			{
				Granular::FScopedOpCleanup Cleanup([&]() { ++UndoCount; });
				Cleanup.Dismiss();
			}
			TestEqual(TEXT("dismissed cleanup never runs"), UndoCount, 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
