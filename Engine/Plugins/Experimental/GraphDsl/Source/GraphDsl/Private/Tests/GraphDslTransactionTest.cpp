// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "GraphDslTransaction.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

BEGIN_DEFINE_SPEC(FGraphDslTransactionSpec, "GraphDsl.Transaction", GraphDslTest::Flags)
END_DEFINE_SPEC(FGraphDslTransactionSpec)

void FGraphDslTransactionSpec::Define()
{
	Describe(TEXT("MutationGuard"), [this]()
	{
		It(TEXT("fires Begin/EndMutation exactly once regardless of nesting"), [this]()
		{
			FTestGraphDslDomain Domain;
			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage());
			{
				FGraphDslMutationGuard Outer(Domain, Asset, FString());
				{
					FGraphDslMutationGuard Inner(Domain, Asset, FString());
					Inner.Complete(true);
				}
				Outer.Complete(true);
			}

			int32 BeginCount = 0;
			int32 EndCount = 0;
			for (const FString& Entry : Domain.CallLog)
			{
				if (Entry == TEXT("BeginMutation")) { ++BeginCount; }
				if (Entry.StartsWith(TEXT("EndMutation"))) { ++EndCount; }
			}
			TestEqual(TEXT("BeginMutation once"), BeginCount, 1);
			TestEqual(TEXT("EndMutation once"), EndCount, 1);
		});

		It(TEXT("passes success from the outermost guard to EndMutation via Complete"), [this]()
		{
			FTestGraphDslDomain Domain;
			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage());
			{
				FGraphDslMutationGuard Guard(Domain, Asset, FString());
				Guard.Complete(true);
			}
			TestTrue(TEXT("EndMutation(true) recorded"), Domain.CallLog.Contains(FString(TEXT("EndMutation(true)"))));
		});

		It(TEXT("the destructor backstop reports failure when Complete was never called"), [this]()
		{
			FTestGraphDslDomain Domain;
			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage());
			{
				FGraphDslMutationGuard Guard(Domain, Asset, FString());
			}
			TestTrue(TEXT("EndMutation(false) recorded"), Domain.CallLog.Contains(FString(TEXT("EndMutation(false)"))));
		});
	});

	Describe(TEXT("TransactionScope"), [this]()
	{
		It(TEXT("Abort ends and undoes the mutation"), [this]()
		{
			if (GEditor == nullptr)
			{
				AddWarning(TEXT("No GEditor; skipping transaction rollback check."));
				return;
			}

			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage(), NAME_None, RF_Transactional);
			Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Original"), TEXT("Type")));

			{
				FGraphDslTransactionScope Transaction(TEXT("GraphDslTest_Abort"), FText::FromString(TEXT("Test rollback")));
				Asset->Modify();
				Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Added"), TEXT("Type")));
				Transaction.Abort();
			}

			TestEqual(TEXT("mutation rolled back to one node"), Asset->Nodes.Num(), 1);
			if (Asset->Nodes.Num() == 1)
			{
				TestEqual(TEXT("survivor is the original"), Asset->Nodes[0].Name, FString(TEXT("Original")));
			}
		});

		It(TEXT("the destructor backstop aborts when neither Commit nor Abort was called"), [this]()
		{
			if (GEditor == nullptr)
			{
				AddWarning(TEXT("No GEditor; skipping transaction backstop check."));
				return;
			}

			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage(), NAME_None, RF_Transactional);
			Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Original"), TEXT("Type")));

			{
				FGraphDslTransactionScope Transaction(TEXT("GraphDslTest_Backstop"), FText::FromString(TEXT("Test backstop")));
				Asset->Modify();
				Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Added"), TEXT("Type")));
				// No Commit and no Abort: the destructor aborts as the exception-safety backstop.
			}

			TestEqual(TEXT("mutation rolled back to one node"), Asset->Nodes.Num(), 1);
		});

		It(TEXT("keeps the mutation when committed"), [this]()
		{
			if (GEditor == nullptr)
			{
				AddWarning(TEXT("No GEditor; skipping transaction commit check."));
				return;
			}

			UGraphDslTestAsset* Asset = NewObject<UGraphDslTestAsset>(GetTransientPackage(), NAME_None, RF_Transactional);
			{
				FGraphDslTransactionScope Transaction(TEXT("GraphDslTest_Commit"), FText::FromString(TEXT("Test commit")));
				Asset->Modify();
				Asset->Nodes.Add(UGraphDslTestAsset::MakeTestNode(TEXT("Added"), TEXT("Type")));
				Transaction.Commit();
			}
			TestEqual(TEXT("mutation kept"), Asset->Nodes.Num(), 1);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
