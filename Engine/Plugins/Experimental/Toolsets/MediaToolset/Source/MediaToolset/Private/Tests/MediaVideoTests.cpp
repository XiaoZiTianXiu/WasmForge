// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Math/UnrealMathUtility.h"
#include "MediaTestUtils.h"
#include "MediaToolset.h"
#include "MediaToolsetInternal.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "Tasks/Task.h"
#include "ToolsetRegistry/ToolCallAsyncResultImageArray.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "MediaToolsetVideo/Mp4EditList.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Video/VideoInternal.h"

#if WITH_EDITOR
#include "FileSystemToolset.h"
#endif

#include <atomic>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MediaToolset::Tests
{
	/** Every member is read or written from the worker thread, so none of them may be unsynchronised. */
	struct FReaderState
	{
		std::atomic<int32> Created{0};
		std::atomic<int32> Destroyed{0};
		std::atomic<int32> Opens{0};
		std::atomic<int32> Decodes{0};
		/** Set if any decode ran on the game thread, which is the regression the async work exists to prevent. */
		std::atomic<bool> bSawGameThread{false};
		/** Simulated decode cost, so a test can tell an off-thread decode from a blocking wait on one. */
		std::atomic<int32> DecodeSleepMilliseconds{0};
		std::atomic<bool> bFailOpen{false};
		std::atomic<bool> bFailDecode{false};
		std::atomic<bool> bDuplicateTimes{false};

		void SetOpenedPath(const FString& Path)
		{
			FScopeLock Lock(&OpenedPathMutex);
			OpenedPath = Path;
		}

		FString GetOpenedPath() const
		{
			FScopeLock Lock(&OpenedPathMutex);
			return OpenedPath;
		}

	private:
		mutable FCriticalSection OpenedPathMutex;
		FString OpenedPath;
	};

	/** Slice of a simulated decode between abort polls, mirroring the real reader's per-sample checks. */
	static constexpr int32 AbortPollMilliseconds = 5;

	class FFakeVideoReader final : public UE::MediaToolsetVideo::IVideoFrameReader
	{
	public:
		explicit FFakeVideoReader(const TSharedRef<FReaderState>& InState)
			: State(InState)
		{
			State->Created.fetch_add(1);
			Info.DurationSeconds = 6;
			Info.Dimensions = FIntPoint(2, 2);
			Info.FrameRate = 30;
			Info.FrameCount = 180;
		}

		virtual ~FFakeVideoReader() override
		{
			State->Destroyed.fetch_add(1);
		}

		virtual bool Open(const FString& Path, FString& OutError) override
		{
			State->Opens.fetch_add(1);
			State->SetOpenedPath(Path);
			if (State->bFailOpen.load())
			{
				OutError = TEXT("Test open failure.");
				return false;
			}
			return true;
		}

		virtual const UE::MediaToolsetVideo::FVideoFileInfo& GetInfo() const override
		{
			return Info;
		}

		virtual bool ReadFrameAt(
			double Time,
			FImage& OutImage,
			double& OutActualTime,
			TFunctionRef<bool()> ShouldAbort,
			FString& OutError) override
		{
			if (IsInGameThread())
			{
				State->bSawGameThread.store(true);
			}
			// Polled across the simulated cost, not only on entry: the real reader polls between
			// decoded samples, and a spec has to be able to cancel a decode already under way.
			const int32 SleepMilliseconds = State->DecodeSleepMilliseconds.load();
			for (int32 ElapsedMilliseconds = 0; ; ElapsedMilliseconds += AbortPollMilliseconds)
			{
				if (ShouldAbort())
				{
					OutError = TEXT("Video decoding was stopped before reaching the requested time.");
					return false;
				}
				if (ElapsedMilliseconds >= SleepMilliseconds)
				{
					break;
				}
				const int32 SliceMilliseconds =
					FMath::Min(AbortPollMilliseconds, SleepMilliseconds - ElapsedMilliseconds);
				FPlatformProcess::Sleep(static_cast<float>(SliceMilliseconds) / 1000.0f);
			}
			State->Decodes.fetch_add(1);
			if (State->bFailDecode.load())
			{
				OutError = TEXT("Test decode failure.");
				return false;
			}
			OutActualTime = State->bDuplicateTimes.load() ? 0.0 : Time;
			OutImage.Init(2, 2, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
			for (uint8& Byte : OutImage.RawData)
			{
				Byte = 255;
			}
			return true;
		}

	private:
		TSharedRef<FReaderState> State;
		UE::MediaToolsetVideo::FVideoFileInfo Info;
	};
}

BEGIN_DEFINE_SPEC(FMediaVideoRequestSpec, "AIAssistant.Toolsets.MediaToolset.Requests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
	TSharedPtr<UE::MediaToolset::Tests::FReaderState> State;

	/**
	 * Waits for the worker to reach a step it counts, pumping the game thread so that the first
	 * tick starts the worker and any completion still lands.
	 *
	 * Drives FTSTicker::GetCoreTicker() directly, so like WaitForCompletion it must never be
	 * called from inside a ticker delegate, nor from inside a game-thread task because it also
	 * calls ProcessThreadUntilIdle.
	 */
	bool WaitForCount(const TCHAR* What, const std::atomic<int32>& Counter, int32 Target)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (Counter.load() < Target && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return TestEqual(What, Counter.load(), Target);
	}

	/**
	 * Whether the specs that need a video operation to run on a thread of its own can run here.
	 *
	 * Those specs exist to prove that a decode stays off the game thread, and that an operation can
	 * be watched, cancelled or drained while it is still running. A host without threads decodes
	 * inline within a single tick and offers neither.
	 */
	bool HasVideoWorkerThreads()
	{
		if (FPlatformProcess::SupportsMultithreading())
		{
			return true;
		}
		AddInfo(TEXT("Skipped: this host decodes inline, with no worker thread to observe."));
		return false;
	}
END_DEFINE_SPEC(FMediaVideoRequestSpec)

void FMediaVideoRequestSpec::Define()
{
	BeforeEach([this]()
	{
		TestTrue(TEXT("Initially idle"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
		State = MakeShared<UE::MediaToolset::Tests::FReaderState>();
		UE::MediaToolset::Private::SetVideoReaderFactoryForTesting([State = State.ToSharedRef()]() -> TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader>
		{
			return MakeUnique<UE::MediaToolset::Tests::FFakeVideoReader>(State);
		});
	});
	AfterEach([this]()
	{
		TestTrue(TEXT("No recurring work"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
		TestEqual(TEXT("All readers destroyed"), State->Destroyed.load(), State->Created.load());
		UE::MediaToolset::Private::SetVideoReaderFactoryForTesting({});
		State.Reset();
	});

	It("Does no video work on dispatch and completes with every requested frame.", [this]()
	{
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		TestEqual(TEXT("No eager reader"), State->Created.load(), 0);
		TestFalse(TEXT("Pending"), Result->bIsComplete);
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Complete"), Result->bIsComplete);
		TestTrue(TEXT("Successful"), Result->Error.IsEmpty());
		TestEqual(TEXT("Three images"), Result->Value.Num(), 3);
		TestEqual(TEXT("Reader destroyed before completion"), State->Destroyed.load(), 1);
	});

	It("Rejects a concurrent video and accepts a new one once the first completes.", [this]()
	{
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> First(UMediaToolset::GetVideoInfo(TEXT("first.mp4")));
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Busy(UMediaToolset::GetVideoInfo(TEXT("second.mp4")));
		TestTrue(TEXT("Busy completes immediately"), Busy->bIsComplete);
		TestTrue(TEXT("Busy error"), Busy->Error.Contains(TEXT("already running")));
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, First.Get()))
		{
			return;
		}
		TestEqual(TEXT("Metadata width"), First->Value.Width, 2);
		TestEqual(TEXT("No metadata decode"), State->Decodes.load(), 0);
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Next(UMediaToolset::GetVideoInfo(TEXT("second.mp4")));
		UE::MediaToolset::Tests::WaitForCompletion(*this, Next.Get());
		TestTrue(TEXT("Follow-up succeeds"), Next->Error.IsEmpty());
		TestEqual(TEXT("Fresh reader for follow-up"), State->Created.load(), 2);
	});

	It("Admits a video operation dispatched from inside the first completion broadcast.", [this]()
	{
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Second;
		bool bSecondRefused = false;
		TStrongObjectPtr<UTestMediaCompletionListener> Listener(NewObject<UTestMediaCompletionListener>());
		Listener->Handler = [&Second, &bSecondRefused](UAsyncFunctionResult*)
		{
			Second.Reset(UMediaToolset::GetVideoInfo(TEXT("second.mp4")));
			bSecondRefused = Second->Error.Contains(TEXT("already running"));
		};

		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> First(
			UMediaToolset::GetVideoInfo(TEXT("first.mp4")));
		// Dispatching once the broadcast has returned would only repeat "Rejects a concurrent video
		// and accepts a new one once the first completes." Admission has to be free while the stack
		// is still inside SetValue, which is where a caller chaining one tool call onto another
		// reaches this module from.
		First->OnCompleted.AddDynamic(Listener.Get(), &UTestMediaCompletionListener::HandleCompleted);
		// The handler writes through references into this frame, and a request can outlive it.
		ON_SCOPE_EXIT
		{
			Listener->Handler = nullptr;
		};
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, First.Get()))
		{
			return;
		}
		TestTrue(TEXT("First succeeds"), First->Error.IsEmpty());
		if (!TestTrue(TEXT("Second dispatched from the broadcast"), Second.IsValid()))
		{
			return;
		}
		TestFalse(TEXT("Second not refused as concurrent"), bSecondRefused);
		TestTrue(TEXT("Second admitted"), Second->Error.IsEmpty());

		// The re-entrant dispatch appends to the live request list while it is being iterated over
		// a defensive copy, so the second request starts a tick later rather than immediately.
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Second.Get()))
		{
			return;
		}
		TestTrue(TEXT("Second succeeds"), Second->Error.IsEmpty());
		TestEqual(TEXT("A reader for each"), State->Created.load(), 2);
	});

	It("Decodes on the calling thread when the platform has no threads.", [this]()
	{
		UE::MediaToolset::Private::SetVideoWorkerDispatchForTesting(
			UE::MediaToolset::Private::EVideoWorkerDispatch::Inline);
		ON_SCOPE_EXIT
		{
			UE::MediaToolset::Private::SetVideoWorkerDispatchForTesting({});
		};
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		TestFalse(TEXT("Nothing decoded on dispatch"), Result->bIsComplete);
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Succeeded"), Result->Error.IsEmpty());
		TestEqual(TEXT("Three images"), Result->Value.Num(), 3);
		// The point of this arm: blocking the game thread is the only thing a platform without
		// threads can do, and doing it is what makes the result real.
		TestTrue(TEXT("Decoded on the game thread"), State->bSawGameThread.load());
		TestEqual(TEXT("Reader released"), State->Destroyed.load(), 1);
		TestTrue(TEXT("Nothing left running"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

	It("Settles as an error when its worker never runs.", [this]()
	{
		// Registered rather than left to the project's warning policy, so this spec answers for the
		// warning itself wherever it runs.
		AddExpectedMessagePlain(TEXT("work never ran to completion"), ELogVerbosity::Warning);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result;
		{
			UE::MediaToolset::Private::SetVideoWorkerDispatchForTesting(
				UE::MediaToolset::Private::EVideoWorkerDispatch::None);
			ON_SCOPE_EXIT
			{
				UE::MediaToolset::Private::SetVideoWorkerDispatchForTesting({});
			};
			Result.Reset(UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
			if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				return;
			}
		}
		// An empty output must never read as a successful decode of nothing, which is what a
		// request whose work never started would otherwise publish.
		TestTrue(TEXT("Settled as unfinished"),
			Result->Error.Contains(TEXT("stopped before it produced a result")));
		TestTrue(TEXT("No images"), Result->Value.IsEmpty());
		TestEqual(TEXT("No reader created"), State->Created.load(), 0);
		TestTrue(TEXT("Nothing left running"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
		// Admission has to come back, or every later video call is refused for work that never ran.
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Next(
			UMediaToolset::GetVideoInfo(TEXT("next.mp4")));
		TestFalse(TEXT("Follow-up not refused as concurrent"), Next->Error.Contains(TEXT("already running")));
		UE::MediaToolset::Tests::WaitForCompletion(*this, Next.Get());
	});

	It("Reaches idle when a listener drains the module from inside the completion broadcast.", [this]()
	{
		bool bDrainRan = false;
		bool bDrainReachedIdle = false;
		TStrongObjectPtr<UTestMediaCompletionListener> Listener(NewObject<UTestMediaCompletionListener>());
		Listener->Handler = [&bDrainRan, &bDrainReachedIdle](UAsyncFunctionResult*)
		{
			bDrainRan = true;
			bDrainReachedIdle = UE::MediaToolset::Private::GetMediaRequests().DrainRequestsForTesting(5.0);
		};

		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Result(
			UMediaToolset::GetVideoInfo(TEXT("example.mp4")));
		// A shutdown reached from a completion listener is what the publish is ordered for. The
		// request is still listed and its own Tick() is still on the stack, so the drain re-enters
		// it: idle is reachable only because the worker was joined and the request retired before
		// the broadcast began, and a re-entry that published a second time would fail this spec
		// through the error the result logs for it.
		Result->OnCompleted.AddDynamic(Listener.Get(), &UTestMediaCompletionListener::HandleCompleted);
		// The handler writes through references into this frame and drains the module, and a
		// request can outlive it.
		ON_SCOPE_EXIT
		{
			Listener->Handler = nullptr;
		};
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Drain ran inside the broadcast"), bDrainRan);
		TestTrue(TEXT("Drain reached idle"), bDrainReachedIdle);
		TestTrue(TEXT("Metadata still published"), Result->Error.IsEmpty());
		TestEqual(TEXT("Metadata width"), Result->Value.Width, 2);
		TestTrue(TEXT("Idle afterwards"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

#if WITH_EDITOR
	It("Captures the legacy working directory before the first video tick.", [this]()
	{
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Result;
		{
			UE::FileSystemToolset::FScopedWorkingDirectory Scope(Directory);
			Result.Reset(UMediaToolset::GetVideoInfo(TEXT("example.mp4")));
		}
		UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get());
		TestTrue(TEXT("Captured absolute path"), FPaths::IsSamePath(State->GetOpenedPath(), FPaths::Combine(Directory, TEXT("example.mp4"))));
	});

#endif

	It("Deduplicates consecutive presentation times.", [this]()
	{
		State->bDuplicateTimes.store(true);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SampleFrames(TEXT("example.mp4"), 0, 6, 3));
		UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get());
		TestEqual(TEXT("All requested times decoded"), State->Decodes.load(), 3);
		TestEqual(TEXT("One image returned"), Result->Value.Num(), 1);
		if (!Result->Value.IsEmpty())
		{
			TestEqual(TEXT("Actual time label"), Result->Value[0].Label.Get(FString()), FString(TEXT("t=0.000s")));
		}
	});

	It("Drains a live request at teardown, settling it and destroying its reader.", [this]()
	{
		if (!HasVideoWorkerThreads())
		{
			return;
		}
		// Slow enough that the worker is still decoding when the drain starts, which is the case
		// the drain exists for.
		State->DecodeSleepMilliseconds.store(100);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 12));
		TestFalse(TEXT("Pending"), Result->bIsComplete);
		if (!WaitForCount(TEXT("Reader open before the drain"), State->Opens, 1))
		{
			return;
		}
		TestTrue(TEXT("Drain completes"),
			UE::MediaToolset::Private::GetMediaRequests().DrainRequestsForTesting(5.0));
		TestTrue(TEXT("Settled"), Result->bIsComplete);
		TestFalse(TEXT("Settled as an error, not an empty success"), Result->Error.IsEmpty());
		TestEqual(TEXT("Reader destroyed"), State->Destroyed.load(), State->Created.load());
		TestTrue(TEXT("Idle afterwards"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

	It("Destroys an active reader and publishes cancellation during shutdown.", [this]()
	{
		if (!HasVideoWorkerThreads())
		{
			return;
		}
		// Two seconds rather than a tenth: the abort predicate ends the sleep early, so this buys
		// the slack that keeps "No decode after shutdown" deterministic and costs no wall clock.
		State->DecodeSleepMilliseconds.store(2000);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		if (!WaitForCount(TEXT("Reader open"), State->Opens, 1))
		{
			return;
		}
		UE::MediaToolset::Private::GetMediaRequests().Shutdown();
		ON_SCOPE_EXIT
		{
			UE::MediaToolset::Private::GetMediaRequests().Initialize();
		};
		TestTrue(TEXT("Canceled result published"), Result->bIsComplete && Result->Error.Contains(TEXT("canceled")));
		TestEqual(TEXT("Reader destroyed"), State->Destroyed.load(), 1);
		// Zero, not one: the first decode was still inside its simulated cost when the shutdown
		// cancelled it.
		TestEqual(TEXT("No decode after shutdown"), State->Decodes.load(), 0);
	});

	for (bool bCancelBeforeOpen : {true, false})
	{
		It(bCancelBeforeOpen ? TEXT("Cancels without creating a reader.") : TEXT("Cancels between frame steps."), [this, bCancelBeforeOpen]()
		{
			// Only the mid-flight arm needs a worker: the other cancels before any work begins.
			if (!bCancelBeforeOpen && !HasVideoWorkerThreads())
			{
				return;
			}
			// Two seconds for the mid-flight arm, so a descheduled game thread between observing
			// decode 1 and cancelling decode 2 cannot cost the exact count below. That arm must
			// let decode 1 finish, so unlike the shutdown spec it really does spend the two
			// seconds. The other arm never reaches a decode and never reads this.
			State->DecodeSleepMilliseconds.store(bCancelBeforeOpen ? 100 : 2000);
			TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
			UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
			TSharedRef<UE::Tasks::FCancellationToken> Cancellation = MakeShared<UE::Tasks::FCancellationToken>();
			Context.CancellationToken = Cancellation;
			Result->SetToolCallContext(Context);
			// Cancelling before the first tick is cancelling before the worker exists, so no
			// reader is ever built; otherwise the second decode is under way when this lands.
			if (!bCancelBeforeOpen && !WaitForCount(TEXT("One frame decoded"), State->Decodes, 1))
			{
				return;
			}
			Cancellation->Cancel();
			UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get());
			TestTrue(TEXT("Cancellation error"), Result->Error.Contains(TEXT("canceled")));
			TestEqual(TEXT("No extra decodes"), State->Decodes.load(), bCancelBeforeOpen ? 0 : 1);
			TestEqual(TEXT("Readers created"), State->Created.load(), bCancelBeforeOpen ? 0 : 1);
			TestTrue(TEXT("No partial results"), Result->Value.IsEmpty());
		});
	}

	for (bool bFailOpen : {true, false})
	{
		It(bFailOpen ? TEXT("Cleans up an open failure.") : TEXT("Cleans up a decode failure."), [this, bFailOpen]()
		{
			State->bFailOpen.store(bFailOpen);
			State->bFailDecode.store(!bFailOpen);
			TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
			UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get());
			TestTrue(TEXT("Original error"), Result->Error.Contains(bFailOpen ? TEXT("open failure") : TEXT("decode failure")));
			TestEqual(TEXT("Reader released"), State->Destroyed.load(), 1);
		});
	}

	It("Never decodes on the game thread.", [this]()
	{
		if (!HasVideoWorkerThreads())
		{
			return;
		}
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Succeeded"), Result->Error.IsEmpty());
		TestFalse(TEXT("No decode ran on the game thread"), State->bSawGameThread.load());
	});

	It("Does not block the game thread waiting for decodes either.", [this]()
	{
		if (!HasVideoWorkerThreads())
		{
			return;
		}
		State->DecodeSleepMilliseconds.store(400);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		double LongestPumpSeconds = 0.0;
		const double Deadline = FPlatformTime::Seconds() + 30.0;
		while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
		{
			const double PumpStart = FPlatformTime::Seconds();
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			LongestPumpSeconds = FMath::Max(LongestPumpSeconds, FPlatformTime::Seconds() - PumpStart);
			FPlatformProcess::SleepNoStats(0.005f);
		}
		if (!TestTrue(TEXT("Completed"), Result->bIsComplete))
		{
			return;
		}
		AddInfo(FString::Printf(TEXT("Longest single pump took %.1f ms."), LongestPumpSeconds * 1000.0));
		// A decode run on, or awaited by, the game thread lands inside one pump, so the longest
		// one is the measurement that answers the claim. The editor's own work is spread across
		// every pump in the run and so does not accumulate into it.
		TestTrue(TEXT("No single pump covers a simulated decode"), LongestPumpSeconds < 0.100);
	});

	It("Settles promptly as an error when cancelled before its worker starts.", [this]()
	{
		State->DecodeSleepMilliseconds.store(100);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 8));
		const double StartSeconds = FPlatformTime::Seconds();
		UE::MediaToolset::Private::GetMediaRequests().RequestCancellationOfAllRequests();
		const double Deadline = StartSeconds + 5.0;
		while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		if (!TestTrue(TEXT("Settled"), Result->bIsComplete))
		{
			return;
		}
		// Eight 100 ms decodes would be 800 ms. Settling well inside that is the promptness claim.
		TestTrue(TEXT("Settled before the remaining decodes could run"),
			FPlatformTime::Seconds() - StartSeconds < 0.500);
		TestFalse(TEXT("Settled as an error, not an empty success"), Result->Error.IsEmpty());
		TestEqual(TEXT("No partial images"), Result->Value.Num(), 0);
	});

	It("Reports a second concurrent request without leaving it unanswered.", [this]()
	{
		State->DecodeSleepMilliseconds.store(100);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> First(
			UMediaToolset::SkimVideo(TEXT("first.mp4"), 8));
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Second(
			UMediaToolset::GetVideoInfo(TEXT("second.mp4")));
		TestTrue(TEXT("Second answered immediately"), Second->bIsComplete);
		TestTrue(TEXT("Second names the conflict"), Second->Error.Contains(TEXT("already running")));
		UE::MediaToolset::Private::GetMediaRequests().RequestCancellationOfAllRequests();
		UE::MediaToolset::Tests::WaitForCompletion(*this, First.Get());
	});

	It("Settles once with an error when cancelled before the first decode.", [this]()
	{
		State->DecodeSleepMilliseconds.store(100);
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 8));
		UE::MediaToolset::Private::GetMediaRequests().RequestCancellationOfAllRequests();
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		const FString SettledError = Result->Error;
		TestTrue(TEXT("Cancellation error"), SettledError.Contains(TEXT("canceled")));
		TestEqual(TEXT("No frame decoded"), State->Decodes.load(), 0);
		TestEqual(TEXT("No reader created"), State->Created.load(), 0);
		// A second settle would replace the error or add a value behind the caller's back.
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		FTSTicker::GetCoreTicker().Tick(0.01f);
		TestEqual(TEXT("Error survives further pumping"), Result->Error, SettledError);
		TestEqual(TEXT("No images"), Result->Value.Num(), 0);
		TestTrue(TEXT("Nothing left running"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

	It("Settles an open failure raised on the worker thread.", [this]()
	{
		State->bFailOpen.store(true);
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Result(
			UMediaToolset::GetVideoInfo(TEXT("example.mp4")));
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Original error"), Result->Error.Contains(TEXT("open failure")));
		TestEqual(TEXT("Opened once"), State->Opens.load(), 1);
		TestEqual(TEXT("No frame decoded"), State->Decodes.load(), 0);
		TestEqual(TEXT("Reader released"), State->Destroyed.load(), 1);
		TestTrue(TEXT("Nothing left running"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

	It("Settles when this platform offers no reader at all.", [this]()
	{
		UE::MediaToolset::Private::SetVideoReaderFactoryForTesting(
			[]() -> TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader>
			{
				return TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader>();
			});
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(
			UMediaToolset::SkimVideo(TEXT("example.mp4"), 3));
		if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			return;
		}
		TestTrue(TEXT("Platform-unsupported error"),
			Result->Error.Contains(TEXT("not available on this platform")));
		TestEqual(TEXT("No reader created"), State->Created.load(), 0);
		TestTrue(TEXT("Nothing left running"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});
}

BEGIN_DEFINE_SPEC(FVideoSamplingSpec, "AIAssistant.Toolsets.MediaToolset.Sampling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FVideoSamplingSpec)

void FVideoSamplingSpec::Define()
{
	It("Uses midpoint spacing and clamps counts.", [this]()
	{
		TArray<double> Times;
		FString Error;
		TestTrue(TEXT("Valid range"), UE::MediaToolset::Private::MakeSampleTimes(0, 6, 6, 30, 3, Times, Error));
		TestEqual(TEXT("Midpoints"), Times, TArray<double>({1, 3, 5}));
		TestTrue(TEXT("Large count"), UE::MediaToolset::Private::MakeSampleTimes(0, 6, 6, 30, 100, Times, Error));
		TestEqual(TEXT("Count capped"), Times.Num(), 30);
		TestTrue(TEXT("Small count"), UE::MediaToolset::Private::MakeSampleTimes(0, 6, 6, 30, 0, Times, Error));
		TestEqual(TEXT("At least one frame"), Times, TArray<double>({3}));
	});

	It("Clamps time ranges and limits short clips to touched frames.", [this]()
	{
		TArray<double> Times;
		FString Error;
		TestTrue(TEXT("Clamped range"), UE::MediaToolset::Private::MakeSampleTimes(-2, 9, 6, 30, 3, Times, Error));
		TestEqual(TEXT("Clamped midpoints"), Times, TArray<double>({1, 3, 5}));
		TestTrue(TEXT("Sub-frame range"), UE::MediaToolset::Private::MakeSampleTimes(0.01, 0.02, 6, 30, 12, Times, Error));
		TestEqual(TEXT("Single frame"), Times.Num(), 1);
		TestTrue(TEXT("Unknown metadata"), UE::MediaToolset::Private::MakeSampleTimes(0, 6, 0, 0, 3, Times, Error));
		TestEqual(TEXT("Unknown rate retains count"), Times.Num(), 3);
	});

	It("Rejects empty, reversed, outside and non-finite ranges.", [this]()
	{
		TArray<double> Times;
		FString Error;
		for (const TPair<double, double>& Range : TArray<TPair<double, double>>{
			{2, 2}, {3, 2}, {7, 8}, {-2, -1}, {0, std::numeric_limits<double>::infinity()},
			{std::numeric_limits<double>::quiet_NaN(), 2}})
		{
			TestFalse(TEXT("Invalid range"), UE::MediaToolset::Private::MakeSampleTimes(Range.Key, Range.Value, 6, 30, 3, Times, Error));
			TestFalse(TEXT("Error supplied"), Error.IsEmpty());
			TestTrue(TEXT("No sample times"), Times.IsEmpty());
		}
		TestFalse(TEXT("Timestamp overflow"), UE::MediaToolset::Private::MakeSampleTimes(0, 1e15, 0, 0, 3, Times, Error));
	});

	It("Checks the accessed span rather than a packed image size.", [this]()
	{
		using UE::MediaToolsetVideo::IsFrameBufferRangeValid;
		TestTrue(TEXT("Packed"), IsFrameBufferRangeValid(16, 0, 8, FIntPoint(2, 2)));
		TestTrue(TEXT("Padded"), IsFrameBufferRangeValid(24, 0, 16, FIntPoint(2, 2)));
		TestTrue(TEXT("Bottom up"), IsFrameBufferRangeValid(24, 16, -16, FIntPoint(2, 2)));
		TestTrue(TEXT("Offset scanline"), IsFrameBufferRangeValid(28, 4, 16, FIntPoint(2, 2)));
		TestFalse(TEXT("Padded short"), IsFrameBufferRangeValid(16, 0, 16, FIntPoint(2, 2)));
		TestFalse(TEXT("Bottom up short"), IsFrameBufferRangeValid(24, 8, -16, FIntPoint(2, 2)));
		TestFalse(TEXT("Negative dimensions"), IsFrameBufferRangeValid(16, 0, 8, FIntPoint(-1, 2)));
		TestFalse(TEXT("Offset beyond end"), IsFrameBufferRangeValid(16, 17, 8, FIntPoint(2, 2)));
		TestFalse(TEXT("Overlapping rows"), IsFrameBufferRangeValid(16, 0, 4, FIntPoint(2, 2)));
		TestFalse(TEXT("Pitch minimum"), IsFrameBufferRangeValid(16, 0, MIN_int32, FIntPoint(2, 2)));
		TestTrue(TEXT("No final-row padding needed"), IsFrameBufferRangeValid(8, 0, 16, FIntPoint(2, 1)));
	});
}

BEGIN_DEFINE_SPEC(FMp4EditListSpec, "AIAssistant.Toolsets.MediaToolset.EditList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
	FString TemporaryDirectory;

	FString WriteFixture(const TCHAR* Name, const TArray<uint8>& Bytes)
	{
		const FString Path = FPaths::Combine(TemporaryDirectory, Name);
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Bytes, *Path));
		return Path;
	}
END_DEFINE_SPEC(FMp4EditListSpec)

void FMp4EditListSpec::Define()
{
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Temporary directory"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
	});
	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
	});

	It("Reads the reordering delay the authored fixture declares.", [this]()
	{
		// The fixture is encoded with B-frames, so its composition times start a
		// couple of frames in and an edit list carries presentation back to zero.
		const FString Path = WriteFixture(TEXT("five.mp4"), UE::MediaToolset::Tests::GetFiveColorVideo());
		TestEqual(TEXT("Offset"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(Path), 0.4, 0.0005);
	});

	It("Reports no offset for input it cannot take one from.", [this]()
	{
		// Each of these must answer zero rather than fail: the caller applies the
		// result unconditionally, so a guess would introduce the skew it removes.
		TestEqual(TEXT("Missing file"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(
				FPaths::Combine(TemporaryDirectory, TEXT("absent.mp4"))), 0.0);

		const FString EmptyPath = WriteFixture(TEXT("empty.mp4"), TArray<uint8>());
		TestEqual(TEXT("Empty file"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(EmptyPath), 0.0);

		const FString NotMediaPath = WriteFixture(TEXT("notmedia.txt"),
			TArray<uint8>({'h', 'e', 'l', 'l', 'o', ' ', 'w', 'o', 'r', 'l', 'd'}));
		TestEqual(TEXT("Not a container"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(NotMediaPath), 0.0);

		const FString CorruptPath = WriteFixture(TEXT("corrupt.mp4"), UE::MediaToolset::Tests::GetCorruptVideo());
		TestEqual(TEXT("Corrupt container"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(CorruptPath), 0.0);
	});

	It("Does not walk past a box that claims more bytes than it has.", [this]()
	{
		// A truncated moov is the shape a malformed file most often takes, and the
		// parser has to refuse it rather than read a length out of neighbouring bytes.
		TArray<uint8> Truncated = UE::MediaToolset::Tests::GetFiveColorVideo();

		// The cut has to land inside moov so its header survives claiming more bytes than
		// remain, which is the bounds check under test. Halving the fixture instead lands in
		// mdat and drops moov entirely, which the parser refuses for the unrelated reason
		// that there is nothing left to find.
		int32 MoovHeaderStart = INDEX_NONE;
		for (int32 Index = 4; Index + 4 <= Truncated.Num(); ++Index)
		{
			if (Truncated[Index] == 'm' && Truncated[Index + 1] == 'o'
				&& Truncated[Index + 2] == 'o' && Truncated[Index + 3] == 'v')
			{
				MoovHeaderStart = Index - 4;
				break;
			}
		}
		if (!TestTrue(TEXT("Fixture carries a moov box"), MoovHeaderStart != INDEX_NONE))
		{
			return;
		}
		Truncated.SetNum(MoovHeaderStart + 16);
		const FString Path = WriteFixture(TEXT("truncated.mp4"), Truncated);
		TestEqual(TEXT("Offset"),
			UE::MediaToolsetVideo::ReadMp4VideoPresentationOffsetSeconds(Path), 0.0);
	});
}

BEGIN_DEFINE_SPEC(FWindowsVideoFrameReaderSpec, "AIAssistant.Toolsets.MediaToolset.WindowsVideo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
	FString TemporaryDirectory;
	FString FiveColorPath;
END_DEFINE_SPEC(FWindowsVideoFrameReaderSpec)

void FWindowsVideoFrameReaderSpec::Define()
{
#if !MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	It("Skips Media Foundation tests on non-Windows hosts.", [this]()
	{
		AddInfo(TEXT("Skipped: video decoding requires Windows Media Foundation."));
	});
#else
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Temporary directory"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
		FiveColorPath = FPaths::Combine(TemporaryDirectory, TEXT("five.mp4"));
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(UE::MediaToolset::Tests::GetFiveColorVideo(), *FiveColorPath));
	});
	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
	});

	It("Reports metadata and audio presence.", [this]()
	{
		TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Result(UMediaToolset::GetVideoInfo(FiveColorPath));
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Width"), Result->Value.Width, 256);
			TestEqual(TEXT("Height"), Result->Value.Height, 144);
			TestEqual(TEXT("Duration"), Result->Value.DurationSeconds, 5.0, 0.1);
			TestEqual(TEXT("FPS"), Result->Value.FrameRate, 5.0, 0.1);
			TestEqual(TEXT("Frame count"), Result->Value.FrameCount, int64(25));
			TestFalse(TEXT("No audio"), Result->Value.bHasAudio);
			TestTrue(TEXT("H264"), Result->Value.VideoCodec.Contains(TEXT("264")));
		}
		const FString AudioPath = FPaths::Combine(TemporaryDirectory, TEXT("audio.mp4"));
		TestTrue(TEXT("Audio fixture written"), FFileHelper::SaveArrayToFile(UE::MediaToolset::Tests::GetVideoWithAudio(), *AudioPath));
		Result.Reset(UMediaToolset::GetVideoInfo(AudioPath));
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestEqual(TEXT("No audio error"), Result->Error, FString());
			TestTrue(TEXT("Audio present"), Result->Value.bHasAudio);
		}
	});

	It("Stops a decode when the abort predicate is already set.", [this]()
	{
		FString UnavailableError;
		if (!UE::MediaToolsetVideo::IsMediaFoundationInstalled(UnavailableError))
		{
			AddInfo(UnavailableError);
			return;
		}
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::IVideoFrameReader::Create();
		if (!TestTrue(TEXT("Reader"), Reader.IsValid()))
		{
			return;
		}
		FString Error;
		if (!TestTrue(TEXT("Open"), Reader->Open(FiveColorPath, Error)))
		{
			return;
		}
		FImage Frame;
		double ActualTime = 0.0;
		TestFalse(TEXT("Aborted read fails"), Reader->ReadFrameAt(2.0, Frame, ActualTime, []() { return true; }, Error));
		TestFalse(TEXT("Abort is explained"), Error.IsEmpty());
	});

	It("Selects the covering frame for forward and backward seeks.", [this]()
	{
		TUniquePtr<UE::MediaToolsetVideo::IVideoFrameReader> Reader = UE::MediaToolsetVideo::IVideoFrameReader::Create();
		FString Error;
		if (!TestTrue(TEXT("Reader opened"), Reader->Open(FiveColorPath, Error)))
		{
			AddError(Error);
			return;
		}
		// Probed rather than assumed to be zero: a file whose leading frames are spent
		// priming the decoder delivers nothing before this, and which frame that is
		// belongs to the decoder, not the fixture.
		FImage FirstImage;
		double FirstFrameTime = 0;
		if (!TestTrue(TEXT("First frame decoded"), Reader->ReadFrameAt(0.0, FirstImage, FirstFrameTime, []() { return false; }, Error)))
		{
			AddError(Error);
			return;
		}

		const FColor Colors[] = {FColor::Red, FColor::Green, FColor::Blue, FColor::Yellow, FColor::White};
		for (double Time : {0.15, 0.95, 1.01, 2.5, 4.99, 1.95, -1.0, 99.0})
		{
			FImage Image;
			double ActualTime = 0;
			if (!TestTrue(TEXT("Frame decoded"), Reader->ReadFrameAt(Time, Image, ActualTime, []() { return false; }, Error)))
			{
				AddError(Error);
				continue;
			}
			TestEqual(TEXT("Decoded dimensions"), FIntPoint(Image.SizeX, Image.SizeY), FIntPoint(256, 144));
			const double ClampedTime = FMath::Clamp(Time, 0.0, 4.999);
			if (ClampedTime < FirstFrameTime)
			{
				TestEqual(TEXT("Answers an early request with the first frame"), ActualTime, FirstFrameTime, 0.001);
			}
			else
			{
				TestTrue(TEXT("Covers request"), ActualTime <= ClampedTime + 0.001 && ClampedTime - ActualTime < 0.201);
			}
			// Keyed off the frame returned rather than the time asked for: the bands are
			// a second wide, so the two disagree whenever the answer is not covering.
			// Keyed off the frame returned rather than the time asked for: the bands are a
			// second wide, and indexing from the first delivered frame cancels any offset.
			const FColor Pixel = Image.AsBGRA8()[Image.SizeX * Image.SizeY / 2];
			const FColor Expected = Colors[FMath::Clamp(FMath::FloorToInt32(ActualTime - FirstFrameTime), 0, 4)];
			TestTrue(TEXT("Frame color"), FMath::Abs(int32(Pixel.R) - Expected.R) <= 8 && FMath::Abs(int32(Pixel.G) - Expected.G) <= 8 && FMath::Abs(int32(Pixel.B) - Expected.B) <= 8);
			TestEqual(TEXT("Opaque alpha"), Pixel.A, uint8(255));
		}
	});

	It("Opens literal filenames containing URL-reserved characters.", [this]()
	{
		for (const TCHAR* Name : {TEXT("take #2.mp4"), TEXT("take 100%.mp4"), TEXT("take %23.mp4")})
		{
			const FString Path = FPaths::Combine(TemporaryDirectory, Name);
			TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(UE::MediaToolset::Tests::GetFiveColorVideo(), *Path));
			TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SampleFrames(Path, 0, 1, 1));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestEqual(TEXT("No error"), Result->Error, FString());
				TestEqual(TEXT("Frame returned"), Result->Value.Num(), 1);
			}
		}
	});

	It("Samples JPEGs without upscaling and clamps output edge limits.", [this]()
	{
		IImageWrapperModule& ImageWrapper = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
		for (const TPair<int32, FIntPoint>& Case : TArray<TPair<int32, FIntPoint>>{
			{1, FIntPoint(64, 36)}, {128, FIntPoint(128, 72)}, {1024, FIntPoint(256, 144)}})
		{
			TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SampleFrames(FiveColorPath, 0, 1, 1, Case.Key));
			if (!UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()) || !TestEqual(TEXT("One frame"), Result->Value.Num(), 1))
			{
				continue;
			}
			TArray<uint8> Bytes;
			TestTrue(TEXT("Base64"), FBase64::Decode(Result->Value[0].Data, Bytes));
			FImage Image;
			if (TestTrue(TEXT("JPEG"), ImageWrapper.DecompressImage(Bytes.GetData(), Bytes.Num(), Image)))
			{
				TestEqual(TEXT("Dimensions"), FIntPoint(Image.SizeX, Image.SizeY), Case.Value);
			}
		}
	});

	It("Skims the full duration with presentation-time labels.", [this]()
	{
		TStrongObjectPtr<UToolCallAsyncResultImageArray> Result(UMediaToolset::SkimVideo(FiveColorPath, 5));
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()) && TestEqual(TEXT("Five frames"), Result->Value.Num(), 5))
		{
			for (int32 Index = 0; Index < 5; ++Index)
			{
				TestEqual(TEXT("JPEG type"), Result->Value[Index].MimeType, FString(TEXT("image/jpeg")));
				TestEqual(TEXT("Covering timestamp"), Result->Value[Index].Label.Get(FString()), FString::Printf(TEXT("t=%d.400s"), Index));
			}
		}
	});

	It("Returns errors for corrupt, non-video and missing files.", [this]()
	{
		const FString CorruptPath = FPaths::Combine(TemporaryDirectory, TEXT("corrupt.mp4"));
		const FString TextPath = FPaths::Combine(TemporaryDirectory, TEXT("notes.txt"));
		TestTrue(TEXT("Corrupt fixture"), FFileHelper::SaveArrayToFile(UE::MediaToolset::Tests::GetCorruptVideo(), *CorruptPath));
		TestTrue(TEXT("Text fixture"), FFileHelper::SaveStringToFile(TEXT("Not a video"), *TextPath));
		for (const FString& Path : TArray<FString>{CorruptPath, TextPath, FPaths::Combine(TemporaryDirectory, TEXT("missing.mp4"))})
		{
			TStrongObjectPtr<UToolCallAsyncResultMediaVideoInfo> Result(UMediaToolset::GetVideoInfo(Path));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestFalse(TEXT("Metadata error"), Result->Error.IsEmpty());
			}
			TStrongObjectPtr<UToolCallAsyncResultImageArray> Skim(UMediaToolset::SkimVideo(Path));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Skim.Get()))
			{
				TestFalse(TEXT("Skim error"), Skim->Error.IsEmpty());
				TestTrue(TEXT("No frames"), Skim->Value.IsEmpty());
			}
		}
	});
#endif
}

#endif
