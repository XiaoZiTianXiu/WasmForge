// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerIngestAsyncResult.h"
#include "CaptureManagerIngestUtils.h"

#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "CaptureData.h"
#include "Misc/AutomationTest.h"
#include "Tasks/Task.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::CaptureManager::IngestAsyncResultTest
{

/** Reaches the result's private cancellation path. */
struct FAccess
{
	static bool Tick(UCaptureManagerIngestAsyncResult& InResult)
	{
		return InResult.TickCancellation();
	}

	static bool IsCancelDispatched(const UCaptureManagerIngestAsyncResult& InResult)
	{
		return InResult.bCancelDispatched;
	}

	static bool IsTicking(const UCaptureManagerIngestAsyncResult& InResult)
	{
		return InResult.TickerHandle.IsValid();
	}

	static TFunction<bool(int32)>& CancelIngestOverride()
	{
		return UE::CaptureManager::Ingest::Private::GetCancelIngestOverride();
	}
};

/** An ID the dispatcher has never issued, so CancelIngest finds nothing and has no side effects. */
static constexpr int32 UnknownIngestId = MAX_int32;

struct FStartedResult
{
	UCaptureManagerIngestAsyncResult* Result = nullptr;
	FCaptureManagerIngestSuccess OnSuccess;
	FCaptureManagerIngestFailed OnFailure;

	explicit FStartedResult(ECaptureManagerIngestType InType = ECaptureManagerIngestType::MonoVideo)
	{
		Result = NewObject<UCaptureManagerIngestAsyncResult>();
		Result->Start(InType, FText::AsCultureInvariant(TEXT("Test")), OnSuccess, OnFailure);
	}

	/** Releases the root if a failed test left the result pending. */
	~FStartedResult()
	{
		if (Result->IsPending())
		{
			OnFailure.ExecuteIfBound(INDEX_NONE, ECaptureManagerIngestType::MonoVideo, FText::GetEmpty());
			OnFailure.ExecuteIfBound(INDEX_NONE, ECaptureManagerIngestType::StereoVideo, FText::GetEmpty());
			OnFailure.ExecuteIfBound(INDEX_NONE, ECaptureManagerIngestType::LiveLinkFace, FText::GetEmpty());
			OnFailure.ExecuteIfBound(INDEX_NONE, ECaptureManagerIngestType::TakeArchive, FText::GetEmpty());
		}
	}
};

}

using namespace UE::CaptureManager;
using namespace UE::CaptureManager::IngestAsyncResultTest;

static constexpr EAutomationTestFlags IngestAsyncResultTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultFailureSettlesOnceTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.FailureSettlesOnce", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultFailureSettlesOnceTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;

	TestTrue(TEXT("Rooted while pending"), Started.Result->IsRooted());

	Started.OnFailure.ExecuteIfBound(7, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Boom")));
	Started.OnFailure.ExecuteIfBound(7, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Again")));
	Started.OnSuccess.ExecuteIfBound(7, ECaptureManagerIngestType::MonoVideo, NewObject<UFootageCaptureData>(GetTransientPackage()));

	TestFalse(TEXT("Root released"), Started.Result->IsRooted());
	TestTrue(TEXT("Complete"), Started.Result->bIsComplete);
	TestEqual(TEXT("First error kept, labeled"), Started.Result->Error, FString(TEXT("[IngestFailed] Boom")));
	TestTrue(TEXT("No success value"), Started.Result->Value.CaptureDataAssetPath.IsNull());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultNotTrackedForExitTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.NotTrackedForExit", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultNotTrackedForExitTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;

	// The dispatcher waits for the ingest at exit; the result settles through the ticker the exit resets.
	TestTrue(TEXT("Rooted while pending"), Started.Result->IsRooted());
	TestFalse(TEXT("Not waited for by the exit"), Started.Result->IsTrackedForExit());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultSuccessSettlesOnceTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.SuccessSettlesOnce", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultSuccessSettlesOnceTest::RunTest(const FString& Parameters)
{
	FStartedResult Started(ECaptureManagerIngestType::TakeArchive);

	// A callback for a different ingest type must not settle this result.
	Started.OnFailure.ExecuteIfBound(3, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Wrong type")));
	TestTrue(TEXT("Mismatched type ignored"), Started.Result->IsPending());

	UFootageCaptureData* Asset = NewObject<UFootageCaptureData>(GetTransientPackage());
	Started.OnSuccess.ExecuteIfBound(3, ECaptureManagerIngestType::TakeArchive, Asset);
	Started.OnFailure.ExecuteIfBound(3, ECaptureManagerIngestType::TakeArchive, FText::AsCultureInvariant(TEXT("Late")));

	TestFalse(TEXT("Root released"), Started.Result->IsRooted());
	TestTrue(TEXT("Complete"), Started.Result->bIsComplete);
	TestTrue(TEXT("No error"), Started.Result->Error.IsEmpty());
	TestTrue(TEXT("Asset path"), Started.Result->Value.CaptureDataAssetPath == FSoftObjectPath(Asset));
	TestEqual(TEXT("Progress complete"), Started.Result->GetProgress(), 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultProgressTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.ProgressMonotonicAndSafeAfterCollection", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultProgressTest::RunTest(const FString& Parameters)
{
	FCaptureManagerIngestConversionProgress Progress;
	TWeakObjectPtr<UCaptureManagerIngestAsyncResult> WeakResult;
	{
		FStartedResult Started;
		WeakResult = Started.Result;
		TestEqual(TEXT("Unknown before the first report"), Started.Result->GetProgress(), -1.0f);

		Progress = Started.Result->MakeConversionProgressCallback();
		Progress.Execute(0.5);
		Progress.Execute(0.4);
		TestEqual(TEXT("Lower value ignored"), Started.Result->GetProgress(), 0.5f);

		Started.OnFailure.ExecuteIfBound(1, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Done")));
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestFalse(TEXT("Settled result collected"), WeakResult.IsValid());

	// A converter worker that outlives the result must not touch it.
	Progress.Execute(0.9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultEarlyCancelTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.Cancel.LatchedUntilIngestIdThenDispatchedOnce", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultEarlyCancelTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;
	UCaptureManagerIngestAsyncResult& Result = *Started.Result;

	TestEqual(TEXT("No IngestId yet"), Result.IngestId, int32(INDEX_NONE));

	Result.Cancel();
	Result.Cancel();

	TestTrue(TEXT("Requested"), Result.ShouldCancel());
	TestTrue(TEXT("Keeps polling while the request waits for an ID"), FAccess::Tick(Result));
	TestFalse(TEXT("Nothing dispatched without an ID"), FAccess::IsCancelDispatched(Result));
	TestTrue(TEXT("Request does not settle the result"), Result.IsPending());

	int32 DispatchCalls = 0;
	TFunction<bool(int32)> PreviousOverride = MoveTemp(FAccess::CancelIngestOverride());
	FAccess::CancelIngestOverride() = [&DispatchCalls](int32)
	{
		++DispatchCalls;
		return true;
	};

	Result.IngestId = UnknownIngestId;
	TestFalse(TEXT("Stops polling once dispatched"), FAccess::Tick(Result));
	TestFalse(TEXT("A later tick does not dispatch again"), FAccess::Tick(Result));

	FAccess::CancelIngestOverride() = MoveTemp(PreviousOverride);

	TestEqual(TEXT("Dispatched once"), DispatchCalls, 1);
	TestTrue(TEXT("Still pending until the dispatcher reports"), Result.IsPending());

	Started.OnFailure.ExecuteIfBound(UnknownIngestId, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Stopped")));
	TestFalse(TEXT("Root released"), Result.IsRooted());
	TestTrue(TEXT("Reported as canceled"), Result.Error.StartsWith(TEXT("[Canceled] ")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultUndispatchedCancelTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.Cancel.UndispatchedRequestKeepsFailureReason", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultUndispatchedCancelTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;
	UCaptureManagerIngestAsyncResult& Result = *Started.Result;

	// Requested, but never sent: there is no IngestId yet when the ingest fails on its own.
	Result.Cancel();
	TestFalse(TEXT("Nothing dispatched without an ID"), FAccess::IsCancelDispatched(Result));

	Started.OnFailure.ExecuteIfBound(INDEX_NONE, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Disk full")));
	TestEqual(TEXT("The real failure is reported, not [Canceled]"), Result.Error, FString(TEXT("[IngestFailed] Disk full")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultTokenCancelTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.Cancel.TokenInstalledAfterStartIsObserved", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultTokenCancelTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;
	UCaptureManagerIngestAsyncResult& Result = *Started.Result;
	Result.IngestId = UnknownIngestId;

	TestTrue(TEXT("No context: keeps polling"), FAccess::Tick(Result));

	// As the dispatcher does, the context arrives only after the library function has returned.
	TSharedRef<UE::Tasks::FCancellationToken> Source = MakeShared<UE::Tasks::FCancellationToken>();
	UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
	Context.CancellationToken = Source;
	Result.SetToolCallContext(Context);

	TestTrue(TEXT("Not canceled yet: keeps polling"), FAccess::Tick(Result));
	Source->Cancel();
	TestFalse(TEXT("Canceled: dispatched and stops polling"), FAccess::Tick(Result));
	TestTrue(TEXT("Dispatched"), FAccess::IsCancelDispatched(Result));
	TestTrue(TEXT("Still pending until the dispatcher reports"), Result.IsPending());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultSyncCancelCompletionTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.Cancel.DispatcherSettlesSynchronouslyWithGarbageCollection", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultSyncCancelCompletionTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;
	UCaptureManagerIngestAsyncResult* Result = Started.Result;
	TWeakObjectPtr<UCaptureManagerIngestAsyncResult> WeakResult(Result);
	Result->IngestId = 42;

	int32 DispatchCalls = 0;
	bool bAliveAfterCollection = false;
	FStartedResult* RawStarted = &Started;

	// Like a dispatcher that fails a queued ingest inline: the result settles and loses its root inside CancelIngest.
	TFunction<bool(int32)> PreviousOverride = MoveTemp(FAccess::CancelIngestOverride());
	FAccess::CancelIngestOverride() = [&DispatchCalls, &bAliveAfterCollection, &WeakResult, RawStarted](int32 InIngestId)
	{
		++DispatchCalls;
		RawStarted->OnFailure.ExecuteIfBound(InIngestId, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Stopped")));
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		bAliveAfterCollection = WeakResult.IsValid();
		return true;
	};

	Result->Cancel();
	const bool bKeepTicking = FAccess::Tick(*Result);

	FAccess::CancelIngestOverride() = MoveTemp(PreviousOverride);

	TestFalse(TEXT("Stops polling"), bKeepTicking);
	TestEqual(TEXT("Dispatched once"), DispatchCalls, 1);
	TestTrue(TEXT("Guard kept the result alive through collection inside the callback"), bAliveAfterCollection);
	TestFalse(TEXT("Settled by the dispatcher"), Result->IsPending());
	TestFalse(TEXT("Root released"), Result->IsRooted());
	TestTrue(TEXT("Reported as canceled"), Result->Error.StartsWith(TEXT("[Canceled] ")));
	TestFalse(TEXT("Ticker removed"), FAccess::IsTicking(*Result));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerIngestAsyncResultTickerRemovedOnSettleTest,
	"CaptureManager.Scripting.Ingest.AsyncResult.Cancel.TickerRemovedOnSettlement", IngestAsyncResultTestFlags)
bool FCaptureManagerIngestAsyncResultTickerRemovedOnSettleTest::RunTest(const FString& Parameters)
{
	FStartedResult Started;
	TestTrue(TEXT("Polling while pending"), FAccess::IsTicking(*Started.Result));

	Started.OnFailure.ExecuteIfBound(1, ECaptureManagerIngestType::MonoVideo, FText::AsCultureInvariant(TEXT("Done")));
	TestFalse(TEXT("Ticker removed on settlement"), FAccess::IsTicking(*Started.Result));
	TestFalse(TEXT("A late tick stops"), FAccess::Tick(*Started.Result));
	return true;
}

#endif
