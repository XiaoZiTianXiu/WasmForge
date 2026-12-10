// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/TransactionBufferOverrideTestObject.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "AsyncFunctionResultEditor/TransactionBufferOverride.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AsyncFunctionResult::TransactionBufferOverrideTest
{
	// Initialized like the editor's own, so installing it is representative.
	inline TStrongObjectPtr<UTransBuffer> MakeCaptureBuffer()
	{
		TStrongObjectPtr<UTransBuffer> Buffer(NewObject<UTransBuffer>(GetTransientPackage()));
		Buffer->Initialize(1 * 1024 * 1024);
		return Buffer;
	}

	// RF_Transactional is what makes Modify() eligible to be recorded, so without it these
	// specs could not tell "not transactional" from "no transaction".
	inline TStrongObjectPtr<UTransactionBufferOverrideTestObject> MakeEditableObject()
	{
		return TStrongObjectPtr<UTransactionBufferOverrideTestObject>(
			NewObject<UTransactionBufferOverrideTestObject>(
				GetTransientPackage(), NAME_None, RF_Transactional));
	}
}

BEGIN_DEFINE_SPEC(FTransactionBufferOverrideSpec,
	"System.AsyncFunctionResult.TransactionBufferOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FTransactionBufferOverrideSpec)

void FTransactionBufferOverrideSpec::Define()
{
	using namespace UE::AsyncFunctionResult;
	using namespace UE::AsyncFunctionResult::TransactionBufferOverrideTest;

	Describe(TEXT("A call given a capture buffer"), [this]()
	{
		It(TEXT("redirects the editor's undo buffer for the burst and restores it after"),
			[this]()
		{
			// The whole mechanism: edits land in the host's buffer, and only while the call
			// occupies the game thread.
			if (!TestNotNull(TEXT("The editor is available"), GEditor)) return;

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			UTransactor* DuringBurst = nullptr;
			bool bActiveDuringBurst = false;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				DuringBurst = GEditor->Trans;
				bActiveDuringBurst = CaptureOverride.IsActive();
			}

			TestTrue(TEXT("The capture buffer is installed for the burst"),
				DuringBurst == static_cast<UTransactor*>(Buffer.Get()));
			TestTrue(TEXT("And the override reports itself active"), bActiveDuringBurst);
			TestTrue(TEXT("The editor's own buffer is back afterwards"),
				GEditor->Trans == OriginalBuffer);
		});

		It(TEXT("installs each call's own buffer"), [this]()
		{
			// Two hosts dispatch through one registry and neither may capture into the
			// other's buffer, which is why the buffer rides the context.
			if (!TestNotNull(TEXT("The editor is available"), GEditor)) return;

			TStrongObjectPtr<UTransBuffer> FirstHostBuffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransBuffer> SecondHostBuffer = MakeCaptureBuffer();

			UTransactor* DuringFirst = nullptr;
			{
				const FTransactionBufferOverride CaptureOverride(FirstHostBuffer.Get());
				DuringFirst = GEditor->Trans;
			}

			UTransactor* DuringSecond = nullptr;
			{
				const FTransactionBufferOverride CaptureOverride(SecondHostBuffer.Get());
				DuringSecond = GEditor->Trans;
			}

			TestTrue(TEXT("The first host captured into its own buffer"),
				DuringFirst == static_cast<UTransactor*>(FirstHostBuffer.Get()));
			TestTrue(TEXT("The second host captured into its own buffer"),
				DuringSecond == static_cast<UTransactor*>(SecondHostBuffer.Get()));
		});

		It(TEXT("restores the editor's buffer between consecutive bursts of one call"), [this]()
		{
			// Between an async tool's bursts the editor must own its buffer again, or the
			// user's edits in the gaps land in the agent's capture.
			if (!TestNotNull(TEXT("The editor is available"), GEditor)) return;

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
			}
			UTransactor* const BetweenBursts = GEditor->Trans;

			UTransactor* DuringSecondBurst = nullptr;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				DuringSecondBurst = GEditor->Trans;
			}

			TestTrue(TEXT("The editor owns its buffer between bursts"),
				BetweenBursts == OriginalBuffer);
			TestTrue(TEXT("And the capture buffer is installed again for the next burst"),
				DuringSecondBurst == static_cast<UTransactor*>(Buffer.Get()));
			TestTrue(TEXT("And restored at the end"), GEditor->Trans == OriginalBuffer);
		});

		It(TEXT("records an edit the work made without a transaction of its own"), [this]()
		{
			// Installing is not enough: Modify() reaches a buffer only through GUndo, which
			// only Begin sets. Its return value is whether it reached one.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();

			bool bRecordedDuringBurst = false;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				bRecordedDuringBurst = EditedObject->Modify();
				EditedObject->Value = 1.0f;
			}

			TestTrue(TEXT("The edit was recorded"), bRecordedDuringBurst);
			TestFalse(TEXT("And an edit outside the burst is not"), EditedObject->Modify());
		});

		It(TEXT("keeps recording after work that opened its own transaction closes it"),
			[this]()
		{
			// A tool's own transaction must nest rather than replace, or its End() takes
			// GUndo away and strands every edit after it.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();

			bool bRecordedInsideWorkTransaction = false;
			bool bRecordedAfterWorkTransaction = false;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());

				GEditor->BeginTransaction(
					FText::FromString(TEXT("Work's own transaction")));
				bRecordedInsideWorkTransaction = EditedObject->Modify();
				EditedObject->Value = 1.0f;
				GEditor->EndTransaction();

				bRecordedAfterWorkTransaction = EditedObject->Modify();
				EditedObject->Value = 2.0f;
			}

			TestTrue(TEXT("The edit inside the work's transaction was recorded"),
				bRecordedInsideWorkTransaction);
			TestTrue(TEXT("And so was the one after the work closed it"),
				bRecordedAfterWorkTransaction);
		});

		It(TEXT("reports work that cancelled the transaction the span opened"), [this]()
		{
			// Cancel takes every nested level at once, so the work cannot cancel only its
			// own: GUndo goes with it and the rest of the span records nothing. Nothing
			// here can prevent that, so the span says so rather than losing it silently.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("cancelled the transaction this span opened"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			bool bRecordedAfterCancel = true;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				EditedObject->Modify();
				EditedObject->Value = 1.0f;

				GEditor->BeginTransaction(FText::FromString(TEXT("Work's own")));
				GEditor->CancelTransaction(0);

				bRecordedAfterCancel = EditedObject->Modify();
			}

			TestFalse(TEXT("Edits after the cancel reached no buffer"), bRecordedAfterCancel);
			TestTrue(TEXT("The editor's buffer was still restored"),
				GEditor->Trans == OriginalBuffer);
		});

		It(TEXT("closes a transaction the work left open, keeping what the span captured"),
			[this]()
		{
			// One End() closes only the override's own level, so an unbalanced Begin would
			// otherwise leave GUndo naming a transaction on a buffer the span has released.
			// Begin nests on one transaction, so the edits made before the work's Begin are
			// in that same transaction and have to survive closing it.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("left a transaction open on the installed buffer"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();

			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				EditedObject->Modify();
				EditedObject->Value = 1.0f;

				GEditor->BeginTransaction(FText::FromString(TEXT("Never ended")));
				EditedObject->Modify();
				EditedObject->Value = 2.0f;
			}

			TestFalse(TEXT("The buffer holds no transaction afterwards"), Buffer->IsActive());
			TestEqual(TEXT("And kept the span's transaction rather than discarding it"),
				Buffer->GetQueueLength(), 1);
			TestFalse(TEXT("An edit afterwards reaches no buffer"), EditedObject->Modify());
		});
	});

	Describe(TEXT("An override constructed over an open transaction"), [this]()
	{
		It(TEXT("installs nothing and leaves that transaction recording"), [this]()
		{
			// Beginning on the capture buffer would take GUndo from the open transaction,
			// and the override's End() cannot give it back.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("has a transaction open"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			GEditor->BeginTransaction(FText::FromString(TEXT("The editor's own")));
			bool bReportedActive = true;
			bool bRecordedDuringBurst = false;
			UTransactor* DuringBurst = nullptr;
			{
				const FTransactionBufferOverride CaptureOverride(Buffer.Get());
				bReportedActive = CaptureOverride.IsActive();
				DuringBurst = GEditor->Trans;
				bRecordedDuringBurst = EditedObject->Modify();
				EditedObject->Value = 1.0f;
			}
			GEditor->EndTransaction();

			TestFalse(TEXT("The override reports itself inactive"), bReportedActive);
			TestTrue(TEXT("The editor's buffer was never displaced"),
				DuringBurst == OriginalBuffer);
			TestTrue(TEXT("And the open transaction kept recording"), bRecordedDuringBurst);
			TestEqual(TEXT("The refused buffer holds no transaction"),
				Buffer->GetQueueLength(), 0);
		});

	});

	Describe(TEXT("A call given no capture buffer"), [this]()
	{
		It(TEXT("leaves the editor's undo buffer alone"), [this]()
		{
			// The ordinary case for a host with no undo story: cost nothing, say nothing.
			if (!TestNotNull(TEXT("The editor is available"), GEditor)) return;

			UTransactor* const OriginalBuffer = GEditor->Trans;

			UTransactor* DuringBurst = nullptr;
			bool bCapturing = false;
			{
				const FTransactionBufferOverride CaptureOverride(nullptr);
				DuringBurst = GEditor->Trans;
				bCapturing = CaptureOverride.IsActive();
			}

			TestTrue(TEXT("Untouched during the burst"), DuringBurst == OriginalBuffer);
			TestFalse(TEXT("No redirect was installed"), bCapturing);
			TestTrue(TEXT("Still untouched afterwards"), GEditor->Trans == OriginalBuffer);
		});

		It(TEXT("leaves another override's redirect alone when it installs nothing"), [this]()
		{
			// Restoring here would hand the editor a buffer another override is mid-capture on.
			if (!TestNotNull(TEXT("The editor is available"), GEditor)) return;

			TStrongObjectPtr<UTransBuffer> ForeignBuffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;
			TOptional<FTransactionBufferOverride> ForeignOverride;
			ForeignOverride.Emplace(ForeignBuffer.Get());
			if (!TestTrue(TEXT("An unrelated override is installed"),
				ForeignOverride->IsActive())) return;

			{
				const FTransactionBufferOverride CaptureOverride(nullptr);
			}

			TestTrue(TEXT("The unrelated override still stands"),
				GEditor->Trans == static_cast<UTransactor*>(ForeignBuffer.Get()));

			ForeignOverride.Reset();
			TestTrue(TEXT("And restoring it is still the owner's to do"),
				GEditor->Trans == OriginalBuffer);
		});
	});

	// Nesting is refused, so a displaced redirect can only come from code assigning
	// GEditor->Trans directly. These pin that such a redirect is left entirely alone.
	Describe(TEXT("An override whose redirect was replaced"), [this]()
	{
		It(TEXT("leaves the replacement redirect in place instead of restoring its own"),
			[this]()
		{
			// Restoring would discard a redirect this override does not own; whoever
			// replaced it owns putting it back.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("no longer the one this override installed"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransBuffer> ReplacementBuffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			TOptional<FTransactionBufferOverride> CaptureOverride;
			CaptureOverride.Emplace(Buffer.Get());
			if (!TestTrue(TEXT("The override installed"), CaptureOverride->IsActive()))
			{
				return;
			}

			GEditor->Trans = ReplacementBuffer.Get();
			CaptureOverride.Reset();

			TestTrue(TEXT("The replacement redirect still stands"),
				GEditor->Trans == static_cast<UTransactor*>(ReplacementBuffer.Get()));

			// The override left both, so this spec undoes them. Transaction first, or GUndo
			// is stranded on a buffer the next spec would write through.
			Buffer->End();
			GEditor->Trans = OriginalBuffer;
		});

		It(TEXT("leaves the current transaction alone rather than ending it"), [this]()
		{
			// End() acts on GUndo, which names whichever buffer began last - not the one
			// End() is called on. Ending here would finalize the replacement's transaction
			// and leave GUndo null, so the rest of their work records nothing.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("no longer the one this override installed"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransBuffer> ReplacementBuffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			TOptional<FTransactionBufferOverride> CaptureOverride;
			CaptureOverride.Emplace(Buffer.Get());
			if (!TestTrue(TEXT("The override installed"), CaptureOverride->IsActive()))
			{
				return;
			}

			GEditor->Trans = ReplacementBuffer.Get();
			CaptureOverride.Reset();

			TestNotNull(TEXT("A transaction is still the current one"), GUndo);
			// The absolute count, not a before/after comparison: an override that never opened
			// a transaction would hold the buffer at zero across the destruction and compare
			// equal to itself.
			TestEqual(TEXT("And the buffer still holds the one transaction it opened"),
				Buffer->GetQueueLength(), 1);

			// The unfinished transaction is this spec's to clean up, since the override
			// deliberately left it: end it on the buffer that opened it, then restore.
			Buffer->End();
			GEditor->Trans = OriginalBuffer;
		});
	});

	Describe(TEXT("An override constructed while another is installed"), [this]()
	{
		It(TEXT("installs nothing and reports itself inactive"), [this]()
		{
			// Overrides do not nest: the inner one would take GUndo from the outer and never
			// give it back. Refusing leaves the installed span's redirect and transaction
			// exactly as they were, and tells the caller its work will not be captured.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}
			AddExpectedError(TEXT("an override is already installed"),
				EAutomationExpectedErrorFlags::Contains, 1);

			TStrongObjectPtr<UTransBuffer> InstalledBuffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransBuffer> RefusedBuffer = MakeCaptureBuffer();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			bool bSecondReportedActive = true;
			UTransactor* DuringSecond = nullptr;
			{
				const FTransactionBufferOverride FirstOverride(InstalledBuffer.Get());
				if (!TestTrue(TEXT("The first override installed"), FirstOverride.IsActive()))
				{
					return;
				}

				{
					const FTransactionBufferOverride SecondOverride(RefusedBuffer.Get());
					bSecondReportedActive = SecondOverride.IsActive();
					DuringSecond = GEditor->Trans;
				}

				TestTrue(TEXT("The first override still holds the redirect after the second "
					"is gone"),
					GEditor->Trans == static_cast<UTransactor*>(InstalledBuffer.Get()));
			}

			TestFalse(TEXT("The second override reports itself inactive"),
				bSecondReportedActive);
			TestTrue(TEXT("And never displaced the first one's redirect"),
				DuringSecond == static_cast<UTransactor*>(InstalledBuffer.Get()));
			TestEqual(TEXT("The refused buffer holds no transaction"),
				RefusedBuffer->GetQueueLength(), 0);
			TestTrue(TEXT("And the editor's own buffer is back at the end"),
				GEditor->Trans == OriginalBuffer);
		});

		It(TEXT("installs again once the earlier override has been destroyed"), [this]()
		{
			// The refusal must not latch. A span that ends releases its claim, or one leaked
			// or displaced override would lock capture out for the rest of the session.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}

			TStrongObjectPtr<UTransBuffer> FirstBuffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransBuffer> SecondBuffer = MakeCaptureBuffer();

			{
				const FTransactionBufferOverride FirstOverride(FirstBuffer.Get());
			}

			const FTransactionBufferOverride SecondOverride(SecondBuffer.Get());
			TestTrue(TEXT("The later override installs"), SecondOverride.IsActive());
			TestTrue(TEXT("And its buffer is the installed one"),
				GEditor->Trans == static_cast<UTransactor*>(SecondBuffer.Get()));
		});

		It(TEXT("quietly defers to it when given the same buffer"), [this]()
		{
			// A sub-tool inheriting its parent's buffer must not error or end the parent's span.
			if (!TestNotNull(TEXT("The editor is available"), GEditor))
			{
				return;
			}

			TStrongObjectPtr<UTransBuffer> Buffer = MakeCaptureBuffer();
			TStrongObjectPtr<UTransactionBufferOverrideTestObject> EditedObject = MakeEditableObject();
			UTransactor* const OriginalBuffer = GEditor->Trans;

			bool bInnerReportedActive = true;
			bool bRecordedDuringInner = false;
			bool bOuterStillRecording = false;
			{
				const FTransactionBufferOverride OuterOverride(Buffer.Get());
				if (!TestTrue(TEXT("The outer override installed"), OuterOverride.IsActive()))
				{
					return;
				}

				{
					const FTransactionBufferOverride InnerOverride(Buffer.Get());
					bInnerReportedActive = InnerOverride.IsActive();
					bRecordedDuringInner = EditedObject->Modify();
					EditedObject->Value = 1.0f;
				}

				bOuterStillRecording = Buffer->IsActive()
					&& GEditor->Trans == static_cast<UTransactor*>(Buffer.Get());
			}

			TestFalse(TEXT("The inner override installs nothing of its own"), bInnerReportedActive);
			TestTrue(TEXT("The inner work is recorded by the outer span"), bRecordedDuringInner);
			TestTrue(TEXT("The outer span is still open after the inner override is gone"),
				bOuterStillRecording);
			TestEqual(TEXT("The buffer holds the outer span's one transaction"),
				Buffer->GetQueueLength(), 1);
			TestTrue(TEXT("And the editor's own buffer is back at the end"),
				GEditor->Trans == OriginalBuffer);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
