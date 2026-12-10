// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UndoHistoryToolset.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FUndoHistoryToolsetSpec, "AIAssistant.Toolsets.EditorToolset.UndoHistoryToolset",
	EAutomationTestFlags::EditorContext
	| EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Creates a finalized editor transaction with the given label by modifying a fresh transient,
	// transactional object, and returns the new transaction's id. A real property change is made so
	// the transaction is recorded (empty transactions are dropped) and has a non-empty historic diff.
	// The transaction buffer keeps a reference to the object, so it stays alive while queued.
	static FGuid MakeTransaction(const FString& Label)
	{
		UCurveFloat* Curve = NewObject<UCurveFloat>(GetTransientPackage());
		Curve->SetFlags(RF_Transactional);

		GEditor->BeginTransaction(FText::FromString(Label));
		Curve->Modify();
		Curve->FloatCurve.AddKey(0.0f, 1.0f);
		GEditor->EndTransaction();

		const int32 NewestIndex = GEditor->Trans->GetQueueLength() - 1;
		const FTransaction* Transaction = GEditor->Trans->GetTransaction(NewestIndex);
		return Transaction ? Transaction->GetId() : FGuid();
	}

	// A label unlikely to collide with any pre-existing transaction, so tests stay robust to whatever
	// is already in the shared undo buffer.
	static FString UniqueLabel(const TCHAR* Prefix)
	{
		return FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
	}

	// Runs Body within a scope where UKismetSystemLibrary::RaiseScriptError is captured, and returns
	// the raised message (empty if none).
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

END_DEFINE_SPEC(FUndoHistoryToolsetSpec)

void FUndoHistoryToolsetSpec::Define()
{
	Describe(TEXT("GetRecentTransactions"), [this]()
	{
		It(TEXT("returns the newest transaction first"), [this]()
		{
			const FString Label = UniqueLabel(TEXT("Recent"));
			MakeTransaction(Label);
			const TArray<FUndoHistoryTransaction> Recent = UUndoHistoryToolset::GetRecentTransactions();
			if (TestTrue(TEXT("At least one transaction"), Recent.Num() > 0))
			{
				TestEqual(TEXT("Newest is the one just created"), Recent[0].Label, Label);
			}
		});

		It(TEXT("caps the result at Count"), [this]()
		{
			MakeTransaction(UniqueLabel(TEXT("CapA")));
			MakeTransaction(UniqueLabel(TEXT("CapB")));
			MakeTransaction(UniqueLabel(TEXT("CapC")));
			TestEqual(TEXT("Count caps the result"),
				UUndoHistoryToolset::GetRecentTransactions(2).Num(), 2);
		});

		It(TEXT("Offset skips the newest transactions"), [this]()
		{
			const FString Older = UniqueLabel(TEXT("OffOlder"));
			const FString Newer = UniqueLabel(TEXT("OffNewer"));
			MakeTransaction(Older);
			MakeTransaction(Newer);
			const TArray<FUndoHistoryTransaction> Skipped = UUndoHistoryToolset::GetRecentTransactions(1, 1);
			if (TestEqual(TEXT("One result"), Skipped.Num(), 1))
			{
				TestEqual(TEXT("Offset 1 returns the second-newest"), Skipped[0].Label, Older);
			}
		});

		It(TEXT("raises for a non-positive Count"), [this]()
		{
			TArray<FUndoHistoryTransaction> Result;
			const FString Error = CaptureError([&Result]()
			{
				Result = UUndoHistoryToolset::GetRecentTransactions(0);
			});
			TestTrue(TEXT("Non-positive Count raises"), Error.Contains(TEXT("must be positive")));
			TestEqual(TEXT("Non-positive Count yields nothing"), Result.Num(), 0);
		});
	});

	Describe(TEXT("SearchTransactions"), [this]()
	{
		It(TEXT("finds an exact label match with zero edit distance"), [this]()
		{
			const FString Label = UniqueLabel(TEXT("SearchExact"));
			const FGuid Id = MakeTransaction(Label);
			const TArray<FUndoHistoryTransactionMatch> Matches =
				UUndoHistoryToolset::SearchTransactions(Label, 5);
			if (TestTrue(TEXT("Found at least one match"), Matches.Num() > 0))
			{
				TestEqual(TEXT("Best match is the exact label"), Matches[0].Label, Label);
				TestEqual(TEXT("Exact match has zero edit distance"), Matches[0].EditDistance, 0);
				TestTrue(TEXT("Best match id matches"), Matches[0].TransactionId == Id);
				TestEqual(TEXT("Newest exact match has recency index 0"), Matches[0].RecencyIndex, 0);
			}
		});

		It(TEXT("ranks a closer label ahead of a farther one"), [this]()
		{
			const FString Stem = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			const FString Close = FString::Printf(TEXT("Rank_%s"), *Stem);
			const FString Far = FString::Printf(TEXT("Rank_%s_with_a_much_longer_suffix"), *Stem);
			MakeTransaction(Far);
			MakeTransaction(Close);
			const TArray<FUndoHistoryTransactionMatch> Matches =
				UUndoHistoryToolset::SearchTransactions(Close, 10);
			if (TestTrue(TEXT("Found matches"), Matches.Num() > 0))
			{
				TestEqual(TEXT("Exact match ranks first"), Matches[0].Label, Close);
			}
		});

		It(TEXT("returns results in recency order for an empty query"), [this]()
		{
			const FString Label = UniqueLabel(TEXT("EmptyQuery"));
			MakeTransaction(Label);
			const TArray<FUndoHistoryTransactionMatch> Matches =
				UUndoHistoryToolset::SearchTransactions(TEXT(""), 1);
			if (TestTrue(TEXT("Found match"), Matches.Num() > 0))
			{
				TestEqual(TEXT("Empty query returns the newest first"), Matches[0].Label, Label);
				TestEqual(TEXT("Newest has recency index 0"), Matches[0].RecencyIndex, 0);
			}
		});

		It(TEXT("raises for a non-positive Count"), [this]()
		{
			TArray<FUndoHistoryTransactionMatch> Matches;
			const FString Error = CaptureError([&Matches]()
			{
				Matches = UUndoHistoryToolset::SearchTransactions(TEXT("anything"), 0);
			});
			TestTrue(TEXT("Non-positive Count raises"), Error.Contains(TEXT("must be positive")));
			TestEqual(TEXT("Non-positive Count yields nothing"), Matches.Num(), 0);
		});
	});

	Describe(TEXT("GetTransactionRecencyIndex"), [this]()
	{
		It(TEXT("returns 0 for the most recent transaction"), [this]()
		{
			const FGuid Id = MakeTransaction(UniqueLabel(TEXT("IdxNewest")));
			TestEqual(TEXT("Newest transaction is recency index 0"),
				UUndoHistoryToolset::GetTransactionRecencyIndex(Id), 0);
		});

		It(TEXT("returns 1 once a newer transaction is added"), [this]()
		{
			const FGuid Id = MakeTransaction(UniqueLabel(TEXT("IdxOlder")));
			MakeTransaction(UniqueLabel(TEXT("IdxNewer")));
			TestEqual(TEXT("Second-newest transaction is recency index 1"),
				UUndoHistoryToolset::GetTransactionRecencyIndex(Id), 1);
		});

		It(TEXT("raises and returns INDEX_NONE for an id not in the buffer"), [this]()
		{
			const FGuid UnknownId = FGuid::NewGuid();
			int32 Result = 0;
			const FString Error = CaptureError([&Result, &UnknownId]()
			{
				Result = UUndoHistoryToolset::GetTransactionRecencyIndex(UnknownId);
			});
			TestEqual(TEXT("Unknown id returns INDEX_NONE"), Result, static_cast<int32>(INDEX_NONE));
			TestTrue(TEXT("Unknown id raises"), Error.Contains(TEXT("undo buffer")));
		});
	});

	Describe(TEXT("GetTransactionDetails"), [this]()
	{
		It(TEXT("returns the transaction's label"), [this]()
		{
			const FString Label = UniqueLabel(TEXT("Details"));
			const FGuid Id = MakeTransaction(Label);
			const FUndoHistoryTransactionDetails Details = UUndoHistoryToolset::GetTransactionDetails(Id);
			TestEqual(TEXT("Label matches"), Details.Label, Label);
		});

		It(TEXT("reports the object modified by the transaction"), [this]()
		{
			const FGuid Id = MakeTransaction(UniqueLabel(TEXT("Modified")));
			const FUndoHistoryTransactionDetails Details = UUndoHistoryToolset::GetTransactionDetails(Id);
			TestTrue(TEXT("At least one object was modified"), Details.TotalModifiedObjects > 0);

			bool bFoundCurve = false;
			for (const FUndoHistoryModifiedObject& Modified : Details.ModifiedObjects)
			{
				if (Modified.ObjectClass.ToString().Contains(TEXT("CurveFloat")))
				{
					bFoundCurve = true;
					TestTrue(TEXT("The modified curve reports at least one changed property"),
						Modified.ChangedProperties.Num() > 0);
				}
			}
			TestTrue(TEXT("The modified curve object is reported"), bFoundCurve);
		});

		It(TEXT("caps the object list at MaxObjects without changing the total"), [this]()
		{
			const FGuid Id = MakeTransaction(UniqueLabel(TEXT("MaxObjects")));
			const FUndoHistoryTransactionDetails Full = UUndoHistoryToolset::GetTransactionDetails(Id);
			const FUndoHistoryTransactionDetails Capped = UUndoHistoryToolset::GetTransactionDetails(Id, 0);
			TestEqual(TEXT("MaxObjects 0 returns no objects"), Capped.ModifiedObjects.Num(), 0);
			TestEqual(TEXT("The cap does not change the reported total"),
				Capped.TotalModifiedObjects, Full.TotalModifiedObjects);
			TestTrue(TEXT("The object list never exceeds the total"),
				Full.ModifiedObjects.Num() <= Full.TotalModifiedObjects);
		});

		It(TEXT("raises for an id not in the buffer"), [this]()
		{
			const FGuid UnknownId = FGuid::NewGuid();
			const FString Error = CaptureError([&UnknownId]()
			{
				UUndoHistoryToolset::GetTransactionDetails(UnknownId);
			});
			TestTrue(TEXT("Unknown id raises"), Error.Contains(TEXT("undo buffer")));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
