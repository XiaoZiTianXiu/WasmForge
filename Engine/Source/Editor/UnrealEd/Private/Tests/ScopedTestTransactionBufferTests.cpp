// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/ScopedTestTransactionBuffer.h"

#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "ScopedTransaction.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::Editor::ScopedTestTransactionBufferTests
{
	UCurveFloat* NewTransientObject()
	{
		return NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transactional);
	}

	// a public, standalone object in its own package, as a test-created asset is
	UCurveFloat* NewPackagedObject()
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/ScopedTestTransactionBufferTests/%s"), *FGuid::NewGuid().ToString()));
		return NewObject<UCurveFloat>(Package, TEXT("Curve"), RF_Public | RF_Standalone | RF_Transactional);
	}

	void ToggleInTransaction(UCurveFloat& Object)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("ScopedTestTransactionBufferTests", "Toggle", "Toggle event curve"));
		Object.Modify();
		Object.bIsEventCurve = !Object.bIsEventCurve;
	}

	// drops the standalone flags that keep a packaged object alive and collects garbage; returns whether the object is gone
	bool ReleaseAndCollect(const TWeakObjectPtr<UCurveFloat>& Object)
	{
		if (UCurveFloat* Alive = Object.Get())
		{
			Alive->ClearFlags(RF_Public | RF_Standalone);
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		return !Object.IsValid();
	}

	struct FHistory
	{
		UTransactor* Buffer = nullptr;
		int32 QueueLength = 0;
		int32 UndoCount = 0;
		FGuid LastId;

		static FHistory Take()
		{
			FHistory History;
			History.Buffer = GEditor->Trans;
			History.QueueLength = History.Buffer->GetQueueLength();
			History.UndoCount = History.Buffer->GetUndoCount();
			if (History.QueueLength > 0)
			{
				History.LastId = History.Buffer->GetTransaction(History.QueueLength - 1)->GetId();
			}
			return History;
		}

		bool operator==(const FHistory& Other) const
		{
			return Buffer == Other.Buffer && QueueLength == Other.QueueLength && UndoCount == Other.UndoCount && LastId == Other.LastId;
		}
	};
}

BEGIN_DEFINE_SPEC(FScopedTestTransactionBufferSpec, "Editor.Transactions.ScopedTestTransactionBuffer"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	// stands in for the user's history, in a scope of its own so the spec leaves the editor's real buffer alone
	TUniquePtr<FScopedTestTransactionBuffer> UserHistory;
	TStrongObjectPtr<UCurveFloat> UserObject;
END_DEFINE_SPEC(FScopedTestTransactionBufferSpec)

void FScopedTestTransactionBufferSpec::Define()
{
	using namespace UE::Editor::ScopedTestTransactionBufferTests;

	BeforeEach([this]()
	{
		UserHistory = MakeUnique<FScopedTestTransactionBuffer>();
		// a failure here skips the test, which would otherwise transact on the editor's real buffer
		if (!TestTrue(TEXT("the stand-in user history is isolated"), UserHistory->IsActive()))
		{
			return;
		}
		UserObject.Reset(NewTransientObject());
		ToggleInTransaction(*UserObject);
		ToggleInTransaction(*UserObject);
	});

	AfterEach([this]()
	{
		UserObject.Reset();
		UserHistory.Reset();
	});

	for (const bool bUserRedoPending : { false, true })
	{
		Describe(bUserRedoPending ? TEXT("With a user redo pending") : TEXT("With no user redo pending"), [this, bUserRedoPending]()
		{
			It(TEXT("leaves the user's undo history exactly as it was"), [this, bUserRedoPending]()
			{
				if (bUserRedoPending && !TestTrue(TEXT("the user's last edit is undone, leaving a redo pending"), GEditor->UndoTransaction()))
				{
					return;
				}
				const FHistory Before = FHistory::Take();
				{
					const FScopedTestTransactionBuffer TestTransactions;
					UCurveFloat* TestObject = NewTransientObject();
					ToggleInTransaction(*TestObject);
					TestTrue(TEXT("the test's transaction went to the private buffer"), GEditor->Trans->IsObjectInTransactionBuffer(TestObject));
				}
				TestTrue(TEXT("the editor's buffer and its history, redo entries included, are as before"), FHistory::Take() == Before);
				// a redo needs no earlier entry, so the redo case holds even when [Undo] UndoBufferSize keeps only the newest transaction
				const bool bUserValue = UserObject->bIsEventCurve;
				TestTrue(TEXT("the user's pending redo, or else the user's last edit, can still be replayed")
					, bUserRedoPending ? GEditor->RedoTransaction() : GEditor->UndoTransaction());
				TestNotEqual(TEXT("replaying it changes the user's object"), UserObject->bIsEventCurve, bUserValue);
			});
		});
	}

	It(TEXT("undoes the test's own transaction, with the editor's undo hooks firing"), [this]()
	{
		const FScopedTestTransactionBuffer TestTransactions;
		UCurveFloat* TestObject = NewTransientObject();
		ToggleInTransaction(*TestObject);
		TestTrue(TEXT("toggled"), TestObject->bIsEventCurve);

		TestTrue(TEXT("the test's transaction is on the private buffer"), TestTransactions.GetBuffer().IsObjectInTransactionBuffer(TestObject));
		const UTransactor& UserBuffer = UserHistory->GetBuffer();
		const int32 UserQueueLength = UserBuffer.GetQueueLength();
		const int32 UserUndoCount = UserBuffer.GetUndoCount();
		const bool bUserValue = UserObject->bIsEventCurve;
		int32 PostUndoRedoCount = 0;
		const FDelegateHandle Handle = FEditorDelegates::PostUndoRedo.AddLambda([&PostUndoRedoCount]()
		{
			++PostUndoRedoCount;
		});
		const bool bUndone = GEditor->UndoTransaction();
		FEditorDelegates::PostUndoRedo.Remove(Handle);

		TestTrue(TEXT("undo succeeded"), bUndone);
		TestFalse(TEXT("the test object is reverted"), TestObject->bIsEventCurve);
		TestEqual(TEXT("PostUndoRedo broadcast once"), PostUndoRedoCount, 1);
		TestEqual(TEXT("the user's object is untouched"), UserObject->bIsEventCurve, bUserValue);
		TestEqual(TEXT("the user's history keeps its entries"), UserBuffer.GetQueueLength(), UserQueueLength);
		TestEqual(TEXT("the user's history was not undone"), UserBuffer.GetUndoCount(), UserUndoCount);
	});

	It(TEXT("lets an object the test's transactions referenced be garbage collected once the scope ends"), [this]()
	{
		TWeakObjectPtr<UCurveFloat> TestObject;
		{
			const FScopedTestTransactionBuffer TestTransactions;
			TestObject = NewPackagedObject();
			ToggleInTransaction(*TestObject);
			TestTrue(TEXT("referenced by the private buffer"), TestTransactions.GetBuffer().IsObjectInTransactionBuffer(TestObject.Get()));
		}
		if (TestTrue(TEXT("still alive until released"), TestObject.IsValid()))
		{
			TestFalse(TEXT("not in the editor's buffer"), GEditor->Trans->IsObjectInTransactionBuffer(TestObject.Get()));
		}
		TestTrue(TEXT("freed by garbage collection"), ReleaseAndCollect(TestObject));
	});

	It(TEXT("Release restores the editor's buffer early, so the test's objects can be collected inside the scope"), [this]()
	{
		UTransactor* EditorBuffer = GEditor->Trans;
		const FHistory Before = FHistory::Take();
		FScopedTestTransactionBuffer TestTransactions;
		TWeakObjectPtr<UCurveFloat> TestObject = NewPackagedObject();
		ToggleInTransaction(*TestObject);

		TestTransactions.Release();
		TestFalse(TEXT("no longer active"), TestTransactions.IsActive());
		TestEqual(TEXT("editor buffer restored"), static_cast<UTransactor*>(GEditor->Trans), EditorBuffer);
		TestTrue(TEXT("the user's history is as before"), FHistory::Take() == Before);
		TestTrue(TEXT("freed by garbage collection before the scope ends"), ReleaseAndCollect(TestObject));

		TestTransactions.Release();
		TestEqual(TEXT("a second Release changes nothing"), static_cast<UTransactor*>(GEditor->Trans), EditorBuffer);
	});

	It(TEXT("keeps the buffer it replaced alive through a garbage collection"), [this]()
	{
		// with the user scope released, the scope under test is the only owner of the editor's real buffer while installed
		UserHistory->Release();
		const TWeakObjectPtr<UTransactor> ReplacedBuffer = GEditor->Trans.Get();
		{
			const FScopedTestTransactionBuffer TestTransactions;
			if (!TestTrue(TEXT("the scope under test is installed"), TestTransactions.IsActive()))
			{
				return;
			}
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}
		TestTrue(TEXT("the replaced buffer survived"), ReplacedBuffer.IsValid());
		TestEqual(TEXT("and is restored"), static_cast<UTransactor*>(GEditor->Trans), ReplacedBuffer.Get());
	});

	It(TEXT("installs nothing when constructed inside an open transaction"), [this]()
	{
		UTransactor* InstalledBuffer = GEditor->Trans;
		const FScopedTransaction OpenTransaction(NSLOCTEXT("ScopedTestTransactionBufferTests", "Open", "Open transaction"));
		FScopedTestTransactionBuffer TestTransactions;
		TestFalse(TEXT("not active"), TestTransactions.IsActive());
		TestEqual(TEXT("the installed buffer is untouched"), static_cast<UTransactor*>(GEditor->Trans), InstalledBuffer);
		TestTransactions.Release();
		TestEqual(TEXT("releasing it changes nothing"), static_cast<UTransactor*>(GEditor->Trans), InstalledBuffer);

		// what construction-script reruns do inside an open transaction
		const TGuardValue<ITransaction*> ClearedUndo(GUndo, nullptr);
		const FScopedTestTransactionBuffer WithUndoCleared;
		TestFalse(TEXT("not active with GUndo cleared either"), WithUndoCleared.IsActive());
	});

	It(TEXT("restores each buffer when nested scopes end"), [this]()
	{
		UTransactor* EditorBuffer = GEditor->Trans;
		{
			const FScopedTestTransactionBuffer Outer;
			TestEqual(TEXT("outer scope routes to its buffer"), static_cast<UTransactor*>(GEditor->Trans), &Outer.GetBuffer());
			{
				const FScopedTestTransactionBuffer Inner;
				TestEqual(TEXT("inner scope routes to its buffer"), static_cast<UTransactor*>(GEditor->Trans), &Inner.GetBuffer());
			}
			TestEqual(TEXT("outer buffer restored"), static_cast<UTransactor*>(GEditor->Trans), &Outer.GetBuffer());
		}
		TestEqual(TEXT("editor buffer restored"), static_cast<UTransactor*>(GEditor->Trans), EditorBuffer);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
