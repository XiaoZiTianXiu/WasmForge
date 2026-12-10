// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "MediaToolsetVideo/FfmpegVideoBackends.h"
#include "MediaToolsetVideo/MediaRequest.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "MediaToolsetVideo/VideoRecording.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "VideoBackendSelection.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#include <atomic>

namespace
{
	struct FFakeWriterState
	{
		std::atomic<int32> Opens{0}, Writes{0}, Finalizes{0}, Destroyed{0};
		std::atomic<int32> FailWriteAt{-1};       // fail the Nth WriteFrame (0-based); -1 never
		std::atomic<bool> bFailOpen{false};
		FEvent* OpenGate = nullptr;               // when set, Open waits on it
		FEvent* WriteGate = nullptr;              // when set, every WriteFrame waits on it
		FEvent* FinalizeGate = nullptr;           // when set, Finalize waits on it
		std::atomic<bool> bFinalizeEntered{false};
	};

	class FFakeWriter final : public UE::MediaToolsetVideo::IVideoFileWriter
	{
	public:
		explicit FFakeWriter(TSharedRef<FFakeWriterState> InState) : State(MoveTemp(InState)) {}
		virtual ~FFakeWriter() override { ++State->Destroyed; }
		virtual bool Open(const FString&, FIntPoint InDimensions, double, FString& OutError) override
		{
			++State->Opens;
			if (State->OpenGate) { State->OpenGate->Wait(); }
			Dimensions = FIntPoint(InDimensions.X & ~1, InDimensions.Y & ~1);
			if (State->bFailOpen) { OutError = TEXT("fake open failure"); return false; }
			return true;
		}
		virtual FIntPoint GetDimensions() const override { return Dimensions; }
		virtual bool WriteFrame(TConstArrayView<FColor>, double, FString& OutError) override
		{
			if (State->WriteGate) { State->WriteGate->Wait(); }
			const int32 Index = State->Writes++;
			if (Index == State->FailWriteAt) { OutError = TEXT("fake write failure"); return false; }
			return true;
		}
		virtual bool Finalize(FString&) override
		{
			State->bFinalizeEntered = true;
			if (State->FinalizeGate) { State->FinalizeGate->Wait(); }
			++State->Finalizes;
			return true;
		}
	private:
		TSharedRef<FFakeWriterState> State;
		FIntPoint Dimensions = FIntPoint::ZeroValue;
	};

	using FRecordingRef = TSharedRef<UE::MediaToolsetVideo::FVideoRecording, ESPMode::ThreadSafe>;

	constexpr int32 FrameEdge = 64;
	constexpr int64 TestFrameBytes = FrameEdge * FrameEdge * sizeof(FColor);

	TArray<FColor> MakeRecordingFrame(FIntPoint Size = FIntPoint(FrameEdge, FrameEdge))
	{
		TArray<FColor> Pixels;
		Pixels.Init(FColor(255, 0, 0), Size.X * Size.Y);
		return Pixels;
	}
}

BEGIN_DEFINE_SPEC(FVideoRecordingSpec, "AIAssistant.Toolsets.MediaToolset.Recording",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TSharedPtr<FFakeWriterState> FakeState;
	FString TempDirectory;

	FEvent* MakeGate()
	{
		return FPlatformProcess::GetSynchEventFromPool(true);
	}

	void InstallFakeWriter()
	{
		TSharedRef<FFakeWriterState> State = FakeState.ToSharedRef();
		UE::MediaToolsetVideo::FVideoRecording::SetWriterFactoryForTesting([State]() -> TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter>
		{
			return MakeUnique<FFakeWriter>(State);
		});
	}

	UE::MediaToolsetVideo::FVideoRecordingSettings MakeSettings(int64 QueueBudgetBytes = 0);

	/**
	 * Records into an ffmpeg child that never reads its stdin, waits until the worker is blocked writing a frame to
	 * it, then checks that Discard and Join return promptly, far inside the stall watchdog's timeout, leaving nothing
	 * on disk. With bPipeOutlivesChild the pipe stays open after the child dies, as when an unrelated process
	 * inherited a copy of its read end.
	 */
	void TestDiscardUnblocksFfmpegWrite(bool bPipeOutlivesChild);

	void OpenGates()
	{
		if (FakeState->OpenGate)
		{
			FakeState->OpenGate->Trigger();
		}
		if (FakeState->WriteGate)
		{
			FakeState->WriteGate->Trigger();
		}
		if (FakeState->FinalizeGate)
		{
			FakeState->FinalizeGate->Trigger();
		}
	}

	/** Polls TryJoin like an owner's tick. On timeout, opens the gates so the forced join cannot hang. */
	void WaitForTerminal(const FRecordingRef& Recording)
	{
		for (double Deadline = FPlatformTime::Seconds() + 10.0; !Recording->TryJoin(); )
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				AddError(TEXT("Timed out"));
				Recording->Discard();
				OpenGates();
				Recording->Join();
				break;
			}
			FPlatformProcess::Sleep(0.005f);
		}
	}
END_DEFINE_SPEC(FVideoRecordingSpec)

// Defined out of the class body: MSVC flags TIntPoint's defaulted copy as deprecated when it is
// first used inside a spec class.
UE::MediaToolsetVideo::FVideoRecordingSettings FVideoRecordingSpec::MakeSettings(int64 QueueBudgetBytes)
{
	UE::MediaToolsetVideo::FVideoRecordingSettings Settings;
	Settings.FilesystemPath = FPaths::Combine(TempDirectory, TEXT("recording.mp4"));
	Settings.Dimensions = FIntPoint(FrameEdge, FrameEdge);
	Settings.NominalFrameRate = 10.0;
	Settings.QueueBudgetBytes = QueueBudgetBytes;
	return Settings;
}

void FVideoRecordingSpec::TestDiscardUnblocksFfmpegWrite(bool bPipeOutlivesChild)
{
	using namespace UE::MediaToolsetVideo;
	FString UnavailableReason;
	if (!IsFfmpegWriterAvailable(UnavailableReason))
	{
		AddInfo(FString::Printf(TEXT("Skipped: the ffmpeg writer is unavailable. %s"), *UnavailableReason));
		return;
	}

	constexpr double WatchdogSeconds = 600.0;
	// The test's copy of ffmpeg's stdin read end, through which it sees frame bytes waiting in the pipe.
	const TSharedRef<std::atomic<void*>> ChildStdInRead = MakeShared<std::atomic<void*>>(nullptr);
	const TSharedRef<std::atomic<bool>> bWriting = MakeShared<std::atomic<bool>>(false);
	FFfmpegWriterTestOptions Options;
	Options.Encoder = TEXT("libx264");
	Options.StallTimeoutSeconds = WatchdogSeconds;
	Options.ArgumentsOverride = {
		TEXT("-hide_banner"), TEXT("-nostdin"), TEXT("-loglevel"), TEXT("error"), TEXT("-re"),
		TEXT("-f"), TEXT("lavfi"), TEXT("-i"), TEXT("color=c=black:s=16x16:r=1"),
		TEXT("-f"), TEXT("null"), TEXT("-"),
	};
#if PLATFORM_WINDOWS
	Options.OnChildStdInRead = [ChildStdInRead](void* ReadEnd)
	{
		*ChildStdInRead = ReadEnd;
	};
#endif
	Options.OnStdInWrite = [bWriting]()
	{
		*bWriting = true;
	};
	FVideoRecording::SetWriterFactoryForTesting([Options]()
	{
		return CreateFfmpegVideoFileWriterForTesting(Options);
	});
	const auto CloseChildStdInRead = [ChildStdInRead]()
	{
		if (void* ReadEnd = ChildStdInRead->exchange(nullptr))
		{
			FPlatformProcess::ClosePipe(ReadEnd, nullptr);
		}
	};
	// Bytes waiting in the pipe mean a write of a frame bigger than the pipe holds has begun and cannot finish.
	// Elsewhere the best sign is that the write is about to begin.
	const auto IsWriteBlocked = [ChildStdInRead, bWriting]()
	{
#if PLATFORM_WINDOWS
		::DWORD Available = 0;
		void* const ReadEnd = ChildStdInRead->load();
		return ReadEnd && ::PeekNamedPipe(ReadEnd, nullptr, 0, nullptr, &Available, nullptr) && Available > 0;
#else
		return bWriting->load();
#endif
	};

	FMediaRequestTracker Tracker(TEXT("RecordingTests"));
	Tracker.Initialize();
	// A frame larger than any pipe buffer, so writing one to a child that never reads blocks.
	FVideoRecordingSettings Settings = MakeSettings();
	Settings.Dimensions = FIntPoint(512, 512);
	FRecordingRef Recording = FVideoRecording::Start(Tracker, Settings);
	// The writer holds the first frame until the second arrives, then writes the first.
	TestTrue(TEXT("The first frame queues"), Recording->EnqueueFrame(MakeRecordingFrame(Settings.Dimensions), 0.0));
	TestTrue(TEXT("The second frame queues"), Recording->EnqueueFrame(MakeRecordingFrame(Settings.Dimensions), 0.1));

	for (const double Deadline = FPlatformTime::Seconds() + 30.0; !IsWriteBlocked() && !Recording->TryJoin(); )
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			break;
		}
		FPlatformProcess::Sleep(0.005f);
	}
	if (!TestTrue(TEXT("The worker is blocked writing a frame to ffmpeg"), IsWriteBlocked()))
	{
		AddError(Recording->GetProgress().Error);
		CloseChildStdInRead();
		Recording->Discard();
		Recording->Join();
		Tracker.Shutdown();
		return;
	}
	if (!bPipeOutlivesChild)
	{
		// Now ffmpeg holds the only read end, so killing it breaks the pipe.
		CloseChildStdInRead();
	}

	const double StartSeconds = FPlatformTime::Seconds();
	Recording->Discard();
	// Bounded, so a write the discard fails to end fails this test rather than hanging the run.
	bool bJoined = Recording->TryJoin();
	for (const double Deadline = StartSeconds + 20.0; !bJoined && FPlatformTime::Seconds() < Deadline; bJoined = Recording->TryJoin())
	{
		FPlatformProcess::Sleep(0.005f);
	}
	const double ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;
	// Releases the write if the discard did not, so the worker can be joined either way.
	CloseChildStdInRead();
	if (!bJoined)
	{
		Recording->Join();
	}
	TestTrue(TEXT("The discard ended the blocked write by itself"), bJoined);
	TestTrue(FString::Printf(TEXT("Discard and Join took %.2f seconds, under 10 with the watchdog at %.0f"), ElapsedSeconds, WatchdogSeconds), ElapsedSeconds < 10.0);
	TestTrue(TEXT("Discarded"), Recording->GetProgress().State == EVideoRecordingState::Discarded);
	TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Settings.FilesystemPath));
	TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Settings.FilesystemPath + TEXT(".partial"))));
	Tracker.Shutdown();
}

void FVideoRecordingSpec::Define()
{
	using namespace UE::MediaToolsetVideo;

	BeforeEach([this]()
	{
		FakeState = MakeShared<FFakeWriterState>();
		TempDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("VideoRecordingTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*TempDirectory, true);
	});

	AfterEach([this]()
	{
		FVideoRecording::SetWriterFactoryForTesting(nullptr);
		FVideoRecording::SetDeleteFileForTesting(nullptr);
		if (FakeState->FinalizeGate)
		{
			FPlatformProcess::ReturnSynchEventToPool(FakeState->FinalizeGate);
			FakeState->FinalizeGate = nullptr;
		}
		if (FakeState->OpenGate)
		{
			FPlatformProcess::ReturnSynchEventToPool(FakeState->OpenGate);
			FakeState->OpenGate = nullptr;
		}
		if (FakeState->WriteGate)
		{
			FPlatformProcess::ReturnSynchEventToPool(FakeState->WriteGate);
			FakeState->WriteGate = nullptr;
		}
		FakeState.Reset();
		IFileManager::Get().DeleteDirectory(*TempDirectory, false, true);
	});

	It("QueuesUpToBudgetThenDrops", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->WriteGate = MakeGate();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings(3 * TestFrameBytes));

		int32 Accepted = 0;
		int32 Dropped = 0;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			if (Recording->EnqueueFrame(MakeRecordingFrame(), Index * 0.1))
			{
				++Accepted;
			}
			else
			{
				++Dropped;
			}
		}
		TestEqual(TEXT("Accepted"), Accepted, 3);
		TestEqual(TEXT("Dropped"), Dropped, 7);
		const FVideoRecordingProgress Queued = Recording->GetProgress();
		TestEqual(TEXT("FramesAccepted"), Queued.FramesAccepted, 3);
		TestEqual(TEXT("FramesDropped"), Queued.FramesDropped, 7);
		TestEqual(TEXT("QueuedBytes, the frame in flight included"), Queued.QueuedBytes, 3 * TestFrameBytes);

		OpenGates();
		Recording->RequestStop();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Finalized"), Done.State == EVideoRecordingState::Finalized);
		TestEqual(TEXT("FramesWritten"), Done.FramesWritten, 3);
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 1);
		TestEqual(TEXT("QueuedBytes released"), Done.QueuedBytes, int64(0));
		Tracker.Shutdown();
	});

	It("EnqueueNeverBlocks", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->WriteGate = MakeGate();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings(3 * TestFrameBytes));

		// Built ahead so that only EnqueueFrame is timed.
		TArray<TArray<FColor>> Frames;
		for (int32 Index = 0; Index < 200; ++Index)
		{
			Frames.Add(MakeRecordingFrame());
		}
		const double StartSeconds = FPlatformTime::Seconds();
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			Recording->EnqueueFrame(MoveTemp(Frames[Index]), Index * 0.01);
		}
		const double ElapsedSeconds = FPlatformTime::Seconds() - StartSeconds;
		TestTrue(FString::Printf(TEXT("200 enqueues took %.2f ms, under 50 ms"), ElapsedSeconds * 1000.0), ElapsedSeconds < 0.05);

		OpenGates();
		Recording->RequestStop();
		WaitForTerminal(Recording);
		Tracker.Shutdown();
	});

	It("StopDuringOpenSettlesOnce", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->OpenGate = MakeGate();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		TestTrue(TEXT("First frame queues while opening"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.0));
		TestTrue(TEXT("Second frame queues while opening"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.1));
		Recording->RequestStop();
		OpenGates();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Finalized"), Done.State == EVideoRecordingState::Finalized);
		TestEqual(TEXT("FramesWritten"), Done.FramesWritten, 2);
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 1);
		Tracker.Shutdown();
	});

	It("DiscardDuringOpenSettlesOnce", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->OpenGate = MakeGate();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		Recording->Discard();
		OpenGates();
		WaitForTerminal(Recording);
		TestTrue(TEXT("Discarded"), Recording->GetProgress().State == EVideoRecordingState::Discarded);
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 0);
		TestEqual(TEXT("Destroyed"), FakeState->Destroyed.load(), 1);
		Tracker.Shutdown();
	});

	It("DiscardMidDrainNeverFinalizes", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->WriteGate = MakeGate();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		for (int32 Index = 0; Index < 3; ++Index)
		{
			TestTrue(TEXT("Frame queues"), Recording->EnqueueFrame(MakeRecordingFrame(), Index * 0.1));
		}
		Recording->RequestStop();
		Recording->Discard();
		OpenGates();
		WaitForTerminal(Recording);
		TestTrue(TEXT("Discarded"), Recording->GetProgress().State == EVideoRecordingState::Discarded);
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 0);
		Tracker.Shutdown();
	});

	It("OpenFailureFailsWithError", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->bFailOpen = true;
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Failed"), Done.State == EVideoRecordingState::Failed);
		TestTrue(FString::Printf(TEXT("Error '%s' carries the open failure"), *Done.Error), Done.Error.Contains(TEXT("fake open failure")));
		TestFalse(TEXT("A later frame is refused"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.0));
		Tracker.Shutdown();
	});

	It("WriteFailureFinalizesWhatItHas", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->FailWriteAt = 2;
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		int32 Accepted = 0;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Accepted += Recording->EnqueueFrame(MakeRecordingFrame(), Index * 0.1) ? 1 : 0;
		}
		Recording->RequestStop();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Finalized"), Done.State == EVideoRecordingState::Finalized);
		TestEqual(TEXT("FramesWritten"), Done.FramesWritten, 2);
		TestTrue(FString::Printf(TEXT("Error '%s' carries the write failure"), *Done.Error), Done.Error.Contains(TEXT("fake write failure")));
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 1);
		// Whether intake stopped before or after the last enqueues, every frame past the two written
		// is counted as dropped.
		TestEqual(TEXT("Written plus dropped covers all five"), Done.FramesWritten + Done.FramesDropped, 5);
		TestEqual(TEXT("Accepted matches the enqueue results"), Done.FramesAccepted, Accepted);
		Tracker.Shutdown();
	});

	It("FirstWriteFailureKeepsWriteError", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->FailWriteAt = 0;
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		Recording->EnqueueFrame(MakeRecordingFrame(), 0.0);
		Recording->RequestStop();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Failed"), Done.State == EVideoRecordingState::Failed);
		TestEqual(TEXT("FramesWritten"), Done.FramesWritten, 0);
		TestTrue(FString::Printf(TEXT("Error '%s' carries the write failure, not 'no frames'"), *Done.Error),
			Done.Error.Contains(TEXT("fake write failure")) && !Done.Error.Contains(TEXT("no frames")));
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 0);
		Tracker.Shutdown();
	});

	It("UndeletableFileAfterLateDiscardNamesIt", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		FakeState->FinalizeGate = MakeGate();
		InstallFakeWriter();
		TSharedRef<std::atomic<int32>> DeleteAttempts = MakeShared<std::atomic<int32>>(0);
		FVideoRecording::SetDeleteFileForTesting([DeleteAttempts](const FString&)
		{
			++*DeleteAttempts;
			return false;
		});
		const FVideoRecordingSettings Settings = MakeSettings();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, Settings);

		TestTrue(TEXT("Frame queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.0));
		Recording->RequestStop();
		for (const double Deadline = FPlatformTime::Seconds() + 10.0; !FakeState->bFinalizeEntered && FPlatformTime::Seconds() < Deadline; )
		{
			FPlatformProcess::Sleep(0.001f);
		}
		TestTrue(TEXT("The worker reached Finalize"), FakeState->bFinalizeEntered.load());
		// Lands while Finalize runs, so the worker finalizes and then has to delete.
		Recording->Discard();
		OpenGates();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Discarded"), Done.State == EVideoRecordingState::Discarded);
		TestTrue(TEXT("The delete was attempted"), DeleteAttempts->load() > 0);
		TestTrue(TEXT("bFinalizedFileKept"), Done.bFinalizedFileKept);
		TestTrue(FString::Printf(TEXT("Error '%s' says the file is still on disk and names it"), *Done.Error),
			Done.Error.Contains(TEXT("still on disk")) && Done.Error.Contains(Settings.FilesystemPath));
		Tracker.Shutdown();
	});

	It("DiscardFinalizedDeletesTheFile", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		InstallFakeWriter();
		TSharedRef<TArray<FString>> Deleted = MakeShared<TArray<FString>>();
		FVideoRecording::SetDeleteFileForTesting([Deleted](const FString& FilesystemPath)
		{
			Deleted->Add(FilesystemPath);
			return true;
		});
		const FVideoRecordingSettings Settings = MakeSettings();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, Settings);

		TestTrue(TEXT("Frame queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.0));
		Recording->RequestStop();
		WaitForTerminal(Recording);
		TestTrue(TEXT("Finalized first"), Recording->GetProgress().State == EVideoRecordingState::Finalized);
		Recording->DiscardFinalized();
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Discarded after the fact"), Done.State == EVideoRecordingState::Discarded);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Done.Error), Done.Error.IsEmpty() && !Done.bFinalizedFileKept);
		TestTrue(TEXT("The finalized file was deleted"), *Deleted == TArray<FString>{ Settings.FilesystemPath });
		Tracker.Shutdown();
	});

	It("IsSupportedHonorsTestSeams", [this]()
	{
		InstallFakeWriter();
		FString Error;
		TestTrue(TEXT("Supported while a test factory is installed"), FVideoRecording::IsSupported(Error));

		FVideoRecording::SetUnsupportedErrorForTesting(TEXT("fake unsupported platform"));
		Error.Reset();
		const bool bForcedSupported = FVideoRecording::IsSupported(Error);
		FVideoRecording::SetUnsupportedErrorForTesting(FString());
		TestFalse(TEXT("The forced error wins over the factory"), bForcedSupported);
		TestEqual(TEXT("The forced error is reported"), Error, FString(TEXT("fake unsupported platform")));

		FVideoRecording::SetWriterFactoryForTesting(nullptr);
		FString PlatformError;
		const bool bPlatformSupported = IVideoFileWriter::IsSupported(PlatformError);
		Error.Reset();
		TestEqual(TEXT("Without seams, IsSupported is the writer's own check"), FVideoRecording::IsSupported(Error), bPlatformSupported);
		TestEqual(TEXT("And reports the writer's own error"), Error, PlatformError);
		EVideoBackend Backend = EVideoBackend::MediaFoundation;
		FString BackendError;
		if (TestTrue(TEXT("r.MediaToolsetVideo.Backend names a backend"), GetSelectedVideoBackend(Backend, BackendError)))
		{
			FString BackendCheckError;
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
			const bool bBackendAvailable = Backend == EVideoBackend::Ffmpeg ? IsFfmpegWriterAvailable(BackendCheckError) : IsMediaFoundationInstalled(BackendCheckError);
#else
			const bool bBackendAvailable = Backend == EVideoBackend::Ffmpeg && IsFfmpegWriterAvailable(BackendCheckError);
#endif
			TestEqual(TEXT("The writer's check is the selected backend's own check"), bPlatformSupported, bBackendAvailable);
		}
	});

	It("NoFramesFailsWithoutFile", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		Recording->RequestStop();
		WaitForTerminal(Recording);
		const FVideoRecordingProgress Done = Recording->GetProgress();
		TestTrue(TEXT("Failed"), Done.State == EVideoRecordingState::Failed);
		TestTrue(FString::Printf(TEXT("Error '%s' says no frames"), *Done.Error), Done.Error.Contains(TEXT("no frames")));
		TestEqual(TEXT("Finalizes"), FakeState->Finalizes.load(), 0);
		Tracker.Shutdown();
	});

	It("RebasesTimesToFirstFrame", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		TestTrue(TEXT("5.0 queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 5.0));
		TestTrue(TEXT("5.1 queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 5.1));
		TestTrue(TEXT("5.2 queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 5.2));
		Recording->RequestStop();
		WaitForTerminal(Recording);
		TestEqual(TEXT("LastFrameTimeSeconds"), Recording->GetProgress().LastFrameTimeSeconds, 0.2, 1e-6);
		Tracker.Shutdown();
	});

	It("RejectsNonIncreasingTimesAndWrongSizes", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		InstallFakeWriter();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, MakeSettings());

		TestTrue(TEXT("1.0 queues"), Recording->EnqueueFrame(MakeRecordingFrame(), 1.0));
		TestFalse(TEXT("1.0 again is refused"), Recording->EnqueueFrame(MakeRecordingFrame(), 1.0));
		TestFalse(TEXT("0.5 is refused"), Recording->EnqueueFrame(MakeRecordingFrame(), 0.5));
		TestFalse(TEXT("A wrong pixel count is refused"), Recording->EnqueueFrame(MakeRecordingFrame(FIntPoint(FrameEdge, FrameEdge - 1)), 2.0));
		Recording->RequestStop();
		WaitForTerminal(Recording);
		Tracker.Shutdown();
	});

	It("DiscardUnblocksAnFfmpegWriteThatIsNeverRead", [this]()
	{
		TestDiscardUnblocksFfmpegWrite(false);
	});

#if PLATFORM_WINDOWS
	// Windows only: elsewhere an abort only kills the child, so a write whose pipe outlives it stays blocked.
	It("DiscardUnblocksAnFfmpegWriteWhosePipeOutlivesTheChild", [this]()
	{
		TestDiscardUnblocksFfmpegWrite(true);
	});
#endif

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	It("RealWriterDiscardLeavesNothing", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		const FVideoRecordingSettings Settings = MakeSettings();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, Settings);

		for (int32 Index = 0; Index < 5; ++Index)
		{
			Recording->EnqueueFrame(MakeRecordingFrame(), Index * 0.1);
		}
		Recording->Discard();
		WaitForTerminal(Recording);
		TestTrue(TEXT("Discarded"), Recording->GetProgress().State == EVideoRecordingState::Discarded);
		TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Settings.FilesystemPath));
		TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Settings.FilesystemPath + TEXT(".partial"))));
		Tracker.Shutdown();
	});

	It("RealWriterOwnerDrainShapeLeavesNothing", [this]()
	{
		FMediaRequestTracker Tracker(TEXT("RecordingTests"));
		Tracker.Initialize();
		const FVideoRecordingSettings Settings = MakeSettings();
		FRecordingRef Recording = FVideoRecording::Start(Tracker, Settings);

		for (int32 Index = 0; Index < 5; ++Index)
		{
			Recording->EnqueueFrame(MakeRecordingFrame(), Index * 0.1);
		}
		// An owner's Cancel, then its timed-out Drain.
		Recording->RequestStop();
		Recording->Discard();
		Recording->Join();
		TestTrue(TEXT("Discarded"), Recording->GetProgress().State == EVideoRecordingState::Discarded);
		TestFalse(TEXT("No .mp4"), IFileManager::Get().FileExists(*Settings.FilesystemPath));
		TestFalse(TEXT("No .partial"), IFileManager::Get().FileExists(*(Settings.FilesystemPath + TEXT(".partial"))));
		Tracker.Shutdown();
	});
#endif
}

#endif // WITH_DEV_AUTOMATION_TESTS
