// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "MediaToolsetVideo/VideoFileWriter.h"
#include "MediaToolsetVideo/VideoRecording.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Recording/EditorViewportIds.h"
#include "Recording/RecordingFrameSource.h"
#include "Recording/RecordingRetention.h"
#include "Recording/SceneCaptureRecorder.h"
#include "SceneCaptureRecordingTestListener.h"
#include "SceneCaptureRecordingTypes.h"
#include "Templates/ValueOrError.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/Class.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"

#include <atomic>
#include <limits>

namespace
{
	namespace SceneCaptureRecording = UE::SceneCaptureToolset::Recording;

	class FFakeSource final : public SceneCaptureRecording::IRecordingFrameSource
	{
	public:
		FIntPoint Size = FIntPoint(64, 36);
		bool bAlive = true;
		int32 Requests = 0;
		/** RequestFrame appends; CollectFrames turns each into a frame. */
		TArray<double> PendingTimes;
		TArray<FString> PendingWarnings;
		bool bStopped = false;
		TArray<TSharedRef<SWidget>> Overlays;
		FString Name = TEXT("Fake viewport");

		virtual FIntPoint GetOutputSize() const override
		{
			return Size;
		}

		virtual bool IsAlive() const override
		{
			return bAlive;
		}

		virtual void RequestFrame(double TimeSeconds) override
		{
			++Requests;
			PendingTimes.Add(TimeSeconds);
		}

		virtual void CollectFrames(TArray<SceneCaptureRecording::FRecordedFrame>& Out) override
		{
			for (double Time : PendingTimes)
			{
				SceneCaptureRecording::FRecordedFrame& Frame = Out.AddDefaulted_GetRef();
				Frame.Pixels.Init(FColor::Red, Size.X * Size.Y);
				Frame.TimeSeconds = Time;
			}
			PendingTimes.Reset();
		}

		virtual void CollectWarnings(TArray<FString>& Out) override
		{
			Out.Append(MoveTemp(PendingWarnings));
			PendingWarnings.Reset();
		}

		virtual void Stop(TArray<SceneCaptureRecording::FRecordedFrame>& Out) override
		{
			CollectFrames(Out);
			bStopped = true;
		}

		virtual void AttachOverlay(const TSharedRef<SWidget>& W) override
		{
			Overlays.Add(W);
		}

		virtual void DetachOverlay(const TSharedRef<SWidget>& W) override
		{
			Overlays.Remove(W);
		}

		virtual TOptional<FVector2D> GetViewportTopRightOnScreen() const override
		{
			return {};
		}

		virtual FString GetViewportName() const override
		{
			return Name;
		}
	};

	/**
	 * What the recorder owns and destroys when a recording settles. Forwards to a test-owned FFakeSource, so its
	 * state stays readable after that.
	 */
	class FFakeSourceProxy final : public SceneCaptureRecording::IRecordingFrameSource
	{
	public:
		explicit FFakeSourceProxy(TSharedRef<FFakeSource> InSource)
			: Source(MoveTemp(InSource))
		{
		}

		virtual FIntPoint GetOutputSize() const override
		{
			return Source->GetOutputSize();
		}

		virtual bool IsAlive() const override
		{
			return Source->IsAlive();
		}

		virtual void RequestFrame(double TimeSeconds) override
		{
			Source->RequestFrame(TimeSeconds);
		}

		virtual void CollectFrames(TArray<SceneCaptureRecording::FRecordedFrame>& Out) override
		{
			Source->CollectFrames(Out);
		}

		virtual void CollectWarnings(TArray<FString>& Out) override
		{
			Source->CollectWarnings(Out);
		}

		virtual void Stop(TArray<SceneCaptureRecording::FRecordedFrame>& Out) override
		{
			Source->Stop(Out);
		}

		virtual void AttachOverlay(const TSharedRef<SWidget>& W) override
		{
			Source->AttachOverlay(W);
		}

		virtual void DetachOverlay(const TSharedRef<SWidget>& W) override
		{
			Source->DetachOverlay(W);
		}

		virtual TOptional<FVector2D> GetViewportTopRightOnScreen() const override
		{
			return Source->GetViewportTopRightOnScreen();
		}

		virtual FString GetViewportName() const override
		{
			return Source->GetViewportName();
		}

	private:
		TSharedRef<FFakeSource> Source;
	};

	struct FFakeWriterState
	{
		std::atomic<int32> Opens{0};
		std::atomic<int32> Writes{0};
		std::atomic<int32> Finalizes{0};
		/** The nominal rate the last Open was given. */
		std::atomic<double> OpenedFrameRate{0.0};
		/** When set, every WriteFrame waits on it. */
		FEvent* WriteGate = nullptr;
		/** When set, every WriteFrame fails. */
		std::atomic<bool> bFailWrites{false};
		/** When set, Finalize waits on it once bFinalizeEntered is set. */
		FEvent* FinalizeGate = nullptr;
		std::atomic<bool> bFinalizeEntered{false};
		/** When set before the recording starts, the writer reports it once, after its first frame. */
		FString WarningAfterFirstWrite;
		/** What the writer reports from GetShortenedSeconds. Set before the recording starts. */
		double ShortenedSeconds = 0.0;
	};

	/** Keeps the real writer's disk contract: a .partial while open, renamed on Finalize, deleted otherwise. */
	class FFakeWriter final : public UE::MediaToolsetVideo::IVideoFileWriter
	{
	public:
		explicit FFakeWriter(TSharedRef<FFakeWriterState> InState)
			: State(MoveTemp(InState))
		{
		}

		virtual ~FFakeWriter() override
		{
			if (!bFinalized && !PartialPath.IsEmpty())
			{
				IFileManager::Get().Delete(*PartialPath, false, true, true);
			}
		}

		virtual bool Open(const FString& FilesystemPath, FIntPoint InDimensions, double FrameRate, FString& OutError) override
		{
			++State->Opens;
			State->OpenedFrameRate = FrameRate;
			FinalPath = FilesystemPath;
			PartialPath = FilesystemPath + TEXT(".partial");
			{
				// Closed at once: only the file's existence matters to these tests.
				const TUniquePtr<FArchive> PartialFile(IFileManager::Get().CreateFileWriter(*PartialPath));
			}
			Dimensions = FIntPoint(InDimensions.X & ~1, InDimensions.Y & ~1);
			return true;
		}

		virtual FIntPoint GetDimensions() const override
		{
			return Dimensions;
		}

		virtual bool WriteFrame(TConstArrayView<FColor> Pixels, double TimeSeconds, FString& OutError) override
		{
			if (State->WriteGate)
			{
				State->WriteGate->Wait();
			}
			++State->Writes;
			if (State->bFailWrites)
			{
				OutError = TEXT("fake write failure");
				return false;
			}
			return true;
		}

		virtual void CollectWarnings(TArray<FString>& OutWarnings) override
		{
			if (!bWarningReported && State->Writes > 0 && !State->WarningAfterFirstWrite.IsEmpty())
			{
				bWarningReported = true;
				OutWarnings.Add(State->WarningAfterFirstWrite);
			}
		}

		virtual double GetShortenedSeconds() const override
		{
			return State->ShortenedSeconds;
		}

		virtual bool Finalize(FString& OutError) override
		{
			State->bFinalizeEntered = true;
			if (State->FinalizeGate)
			{
				State->FinalizeGate->Wait();
			}
			++State->Finalizes;
			bFinalized = IFileManager::Get().Move(*FinalPath, *PartialPath);
			if (!bFinalized)
			{
				OutError = TEXT("fake rename failure");
			}
			return bFinalized;
		}

	private:
		TSharedRef<FFakeWriterState> State;
		FString FinalPath;
		FString PartialPath;
		FIntPoint Dimensions = FIntPoint::ZeroValue;
		bool bFinalized = false;
		bool bWarningReported = false;
	};

	using FRecordingResultPtr = TStrongObjectPtr<UToolCallAsyncResultSceneCaptureRecording>;

	FRecordingResultPtr MakeRecordingResult()
	{
		return FRecordingResultPtr(NewObject<UToolCallAsyncResultSceneCaptureRecording>());
	}

	TStrongObjectPtr<USceneCaptureRecordingTestListener> ListenTo(UToolCallAsyncResultSceneCaptureRecording* Result)
	{
		TStrongObjectPtr<USceneCaptureRecordingTestListener> Listener(NewObject<USceneCaptureRecordingTestListener>());
		Result->OnCompleted.AddDynamic(Listener.Get(), &USceneCaptureRecordingTestListener::OnResultCompleted);
		return Listener;
	}

	int32 CountOccurrences(const TArray<FString>& Strings, const FString& Needle)
	{
		int32 Count = 0;
		for (const FString& String : Strings)
		{
			Count += String.Contains(Needle) ? 1 : 0;
		}
		return Count;
	}

	FString JoinWarnings(const TArray<FString>& Warnings)
	{
		return FString::Join(Warnings, TEXT(" | "));
	}
}

BEGIN_DEFINE_SPEC(FSceneCaptureRecordingSpec, "AIAssistant.Toolsets.SceneCaptureToolset.Recording",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
	double FakeNow = 1000.0;
	TOptional<uint64> FakeFreeBytes;
	/** What the recorder finds for a GameViewport recording's World. */
	TOptional<FSceneCaptureWorldInfo> FakeWorldInfo;
	TSharedPtr<FFakeSource> Source;
	TSharedPtr<FFakeWriterState> WriterState;
	FString Directory;
	int32 SourcesCreated = 0;

	SceneCaptureRecording::FSceneCaptureRecorder& Recorder()
	{
		return SceneCaptureRecording::FSceneCaptureRecorder::Get();
	}

	void InstallHooks();

	FSceneCaptureRecordingOptions MakeOptions() const
	{
		FSceneCaptureRecordingOptions Options;
		Options.Source = ESceneCaptureRecordingSource::GameViewport;
		return Options;
	}

	/** Starts a recording that must succeed, returning its id. */
	FGuid StartRecording(const FSceneCaptureRecordingOptions& Options)
	{
		FSceneCaptureRecordingStatus Status;
		FString Error;
		TestTrue(FString::Printf(TEXT("Start succeeds (error: '%s')"), *Error), Recorder().Start(Options, {}, Status, Error));
		return Status.RecordingId;
	}

	/** Start's error for Options, or empty when it unexpectedly succeeded. */
	FString StartError(const FSceneCaptureRecordingOptions& Options)
	{
		FSceneCaptureRecordingStatus Status;
		FString Error;
		if (Recorder().Start(Options, {}, Status, Error))
		{
			AddError(TEXT("Start succeeded where it should have failed"));
			Recorder().ResetForTesting();
			return FString();
		}
		return Error;
	}

	/** Steps the fake clock evenly over Ticks ticks of the active recording. */
	void Advance(double Seconds, int32 Ticks)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			FakeNow += Seconds / Ticks;
			Recorder().TickForTesting();
		}
	}

	void OpenWriteGate()
	{
		if (WriterState->WriteGate)
		{
			WriterState->WriteGate->Trigger();
		}
		if (WriterState->FinalizeGate)
		{
			WriterState->FinalizeGate->Trigger();
		}
	}

	/** Waits, without ticking the recorder, until Condition holds on the encode worker. False, having failed the test, on timeout. */
	bool WaitForWorker(const TCHAR* What, TFunctionRef<bool()> Condition)
	{
		for (const double DeadlineSeconds = FPlatformTime::Seconds() + 10.0; !Condition(); )
		{
			if (FPlatformTime::Seconds() > DeadlineSeconds)
			{
				AddError(FString::Printf(TEXT("Timed out waiting for %s"), What));
				return false;
			}
			FPlatformProcess::Sleep(0.001f);
		}
		return true;
	}

	bool IsActiveEncoderFinalized()
	{
		const TOptional<UE::MediaToolsetVideo::EVideoRecordingState> State = Recorder().GetActiveEncoderStateForTesting();
		return State.IsSet() && State.GetValue() == UE::MediaToolsetVideo::EVideoRecordingState::Finalized;
	}

	/** Ticks until Result completes; the encode worker is a real thread. On timeout, opens the gate and resets. */
	void WaitSettled(UToolCallAsyncResultSceneCaptureRecording* Result)
	{
		for (const double DeadlineSeconds = FPlatformTime::Seconds() + 10.0; !Result->bIsComplete; )
		{
			if (FPlatformTime::Seconds() > DeadlineSeconds)
			{
				AddError(TEXT("Timed out waiting for the recording to settle"));
				OpenWriteGate();
				Recorder().ResetForTesting();
				return;
			}
			Recorder().TickForTesting();
			FPlatformProcess::Sleep(0.005f);
		}
	}

	/** Stops RecordingId and waits for the result. */
	FRecordingResultPtr StopAndWait(const FGuid& RecordingId)
	{
		FRecordingResultPtr Result = MakeRecordingResult();
		Recorder().Stop(RecordingId, Result.Get());
		WaitSettled(Result.Get());
		return Result;
	}

	TArray<FString> ListDirectory() const
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(Directory, TEXT("*")), true, false);
		return Files;
	}

	TOptional<FSceneCaptureRecordingStatus> FindListed(const FGuid& RecordingId)
	{
		for (const FSceneCaptureRecordingStatus& Status : Recorder().List())
		{
			if (Status.RecordingId == RecordingId)
			{
				return Status;
			}
		}
		AddError(FString::Printf(TEXT("Recording %s is not listed"), *RecordingId.ToString()));
		return {};
	}
END_DEFINE_SPEC(FSceneCaptureRecordingSpec)

void FSceneCaptureRecordingSpec::InstallHooks()
{
	SceneCaptureRecording::FRecorderHooks Hooks;
	Hooks.Now = [this]()
	{
		return FakeNow;
	};
	Hooks.FreeDiskBytes = [this](const FString&)
	{
		return FakeFreeBytes;
	};
	Hooks.CreateSource = [this](const FSceneCaptureRecordingOptions&, FIntPoint& OutOutputSize, FString&) -> TUniquePtr<SceneCaptureRecording::IRecordingFrameSource>
	{
		++SourcesCreated;
		OutOutputSize = Source->Size;
		return MakeUnique<FFakeSourceProxy>(Source.ToSharedRef());
	};
	Hooks.FindWorldInfo = [this](const UWorld*)
	{
		return FakeWorldInfo;
	};
	Hooks.RecordingsDirectory = Directory;
	Hooks.bShowIndicator = false;
	Recorder().SetHooksForTesting(MoveTemp(Hooks));

	TSharedRef<FFakeWriterState> State = WriterState.ToSharedRef();
	UE::MediaToolsetVideo::FVideoRecording::SetWriterFactoryForTesting([State]() -> TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter>
	{
		return MakeUnique<FFakeWriter>(State);
	});
}

void FSceneCaptureRecordingSpec::Define()
{
	BeforeEach([this]()
	{
		FakeNow = 1000.0;
		FakeFreeBytes = static_cast<uint64>(100) * 1024 * 1024 * 1024;
		SourcesCreated = 0;
		Source = MakeShared<FFakeSource>();
		WriterState = MakeShared<FFakeWriterState>();
		Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("SceneCaptureRecordingTests"),
			FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*Directory, true);
		InstallHooks();
	});

	AfterEach([this]()
	{
		// Opened first, so the reset's join cannot wait on a writer held at the gate.
		OpenWriteGate();
		Recorder().ResetForTesting();
		Recorder().SetHooksForTesting({});
		UE::MediaToolsetVideo::FVideoRecording::SetWriterFactoryForTesting(nullptr);
		UE::MediaToolsetVideo::FVideoRecording::SetUnsupportedErrorForTesting(FString());
		UE::MediaToolsetVideo::FVideoRecording::SetDeleteFileForTesting(nullptr);
		if (WriterState->WriteGate)
		{
			FPlatformProcess::ReturnSynchEventToPool(WriterState->WriteGate);
			WriterState->WriteGate = nullptr;
		}
		if (WriterState->FinalizeGate)
		{
			FPlatformProcess::ReturnSynchEventToPool(WriterState->FinalizeGate);
			WriterState->FinalizeGate = nullptr;
		}
		WriterState.Reset();
		Source.Reset();
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	});

	It("StartReturnsStatusAndListShowsActive", [this]()
	{
		FSceneCaptureRecordingStatus Status;
		FString Error;
		TestTrue(TEXT("Start succeeds"), Recorder().Start(MakeOptions(), {}, Status, Error));
		TestTrue(TEXT("bActive"), Status.bActive);
		TestTrue(TEXT("RecordingId is set"), Status.RecordingId.IsValid());
		TestEqual(TEXT("Width"), Status.Width, 64);
		TestEqual(TEXT("Height"), Status.Height, 36);
		TestEqual(TEXT("ViewportName comes from the source"), Status.ViewportName, FString(TEXT("Fake viewport")));
		TestEqual(TEXT("List entries"), Recorder().List().Num(), 1);
	});

	It("SecondStartNamesActiveId", [this]()
	{
		const FGuid FirstId = StartRecording(MakeOptions());
		const FString Error = StartError(MakeOptions());
		const FString FirstIdText = FirstId.ToString(EGuidFormats::DigitsWithHyphens);
		TestTrue(FString::Printf(TEXT("Error '%s' names %s"), *Error, *FirstIdText), Error.Contains(FirstIdText));
	});

	It("RateLimitsToFrameRate", [this]()
	{
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.FrameRate = 10.f;
		StartRecording(Options);
		Advance(1.0, 60);
		TestTrue(FString::Printf(TEXT("%d requests in [10, 11]"), Source->Requests), Source->Requests >= 10 && Source->Requests <= 11);
	});

	It("ZeroFrameRateRequestsEveryTick", [this]()
	{
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.FrameRate = 0.f;
		StartRecording(Options);
		Advance(1.0, 60);
		TestEqual(TEXT("Requests"), Source->Requests, 60);
	});

	It("SubOneFpsUsesTheWriterFloorForTheLastFrame", [this]()
	{
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.FrameRate = 0.0001f;
		const FGuid Id = StartRecording(Options);
		Advance(0.5, 30);
		const FRecordingResultPtr Result = StopAndWait(Id);
		const FSceneCaptureRecordingResult& Value = Result->Value;
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestEqual(TEXT("The writer is opened at the 1 fps floor"), WriterState->OpenedFrameRate.load(), 1.0);
		TestEqual(TEXT("FrameCount"), Value.FrameCount, 1);
		// One frame shown for the floor's one second, not the requested rate's 10,000.
		TestTrue(FString::Printf(TEXT("DurationSeconds %g in [1, 1.5]"), Value.DurationSeconds), Value.DurationSeconds >= 1.0 && Value.DurationSeconds <= 1.5);
	});

	It("ListAndStopReturnNoPIEWorld", [this]()
	{
		UWorld* AnyWorld = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.World())
			{
				AnyWorld = Context.World();
				break;
			}
		}
		if (!TestNotNull(TEXT("A world exists to stand in for the recorded one"), AnyWorld))
		{
			return;
		}
		for (const EWorldType::Type WorldType : { EWorldType::PIE, EWorldType::Game })
		{
			const FString TypeName = LexToString(WorldType);
			FSceneCaptureWorldInfo Info;
			Info.World = AnyWorld;
			Info.WorldType = WorldType;
			Info.MapPath = TEXT("/Game/Maps/RecordedMap");
			Info.PIEInstance = 2;
			FakeWorldInfo = Info;
			FSceneCaptureRecordingOptions Options = MakeOptions();
			Options.World = AnyWorld;
			const FGuid Id = StartRecording(Options);
			Advance(0.2, 6);
			const FRecordingResultPtr Stopped = StopAndWait(Id);
			TOptional<FSceneCaptureWorldInfo> Listed;
			for (const FSceneCaptureRecordingStatus& Status : Recorder().List())
			{
				if (Status.RecordingId == Id && Status.Result.IsSet())
				{
					Listed = Status.Result->World;
				}
			}
			const bool bExpectWorld = WorldType == EWorldType::Game;
			const auto CheckWorld = [this, &TypeName, &Info, AnyWorld, bExpectWorld](const TCHAR* Path, const TOptional<FSceneCaptureWorldInfo>& Returned)
			{
				if (!TestTrue(FString::Printf(TEXT("%s %s: World info is returned"), *TypeName, Path), Returned.IsSet()))
				{
					return;
				}
				TestEqual(FString::Printf(TEXT("%s %s: MapPath is kept"), *TypeName, Path), Returned->MapPath, Info.MapPath);
				TestEqual(FString::Printf(TEXT("%s %s: PIEInstance is kept"), *TypeName, Path), Returned->PIEInstance, Info.PIEInstance);
				TestTrue(FString::Printf(TEXT("%s %s: the world pointer is %s"), *TypeName, Path, bExpectWorld ? TEXT("returned") : TEXT("unset")),
					Returned->World.Get() == (bExpectWorld ? AnyWorld : nullptr));
			};
			CheckWorld(TEXT("Stop"), Stopped->Value.World);
			CheckWorld(TEXT("List"), Listed);
		}
	});

	It("DurationLimitFinalizesAndLaterStopReturnsStored", [this]()
	{
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.MaxDurationSeconds = 0.5f;
		const FGuid Id = StartRecording(Options);
		Advance(1.0, 60);
		const FRecordingResultPtr First = StopAndWait(Id);
		const FSceneCaptureRecordingResult& Value = First->Value;
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *First->Error), First->Error.IsEmpty());
		TestTrue(TEXT("StopReason is DurationLimit"), Value.StopReason == ESceneCaptureRecordingStopReason::DurationLimit);
		TestTrue(FString::Printf(TEXT("FilePath '%s' is a /Saved/ virtual path to a Viewport_ file"), *Value.FilePath),
			Value.FilePath.StartsWith(TEXT("/Saved/")) && Value.FilePath.Contains(TEXT("/Viewport_")));
		TestTrue(TEXT("FrameCount > 0"), Value.FrameCount > 0);
		TestTrue(TEXT("The file exists"), IFileManager::Get().FileExists(*Value.FilesystemPath));
		TestEqual(TEXT("The result's ViewportName comes from the source"), Value.ViewportName, FString(TEXT("Fake viewport")));

		const FRecordingResultPtr Second = StopAndWait(Id);
		TestTrue(TEXT("Second Stop has no error"), Second->Error.IsEmpty());
		TestEqual(TEXT("Same FilePath"), Second->Value.FilePath, Value.FilePath);
		TestEqual(TEXT("Same FilesystemPath"), Second->Value.FilesystemPath, Value.FilesystemPath);
		TestEqual(TEXT("Same FrameCount"), Second->Value.FrameCount, Value.FrameCount);
		TestEqual(TEXT("Same DroppedFrameCount"), Second->Value.DroppedFrameCount, Value.DroppedFrameCount);
		TestEqual(TEXT("Same DurationSeconds"), Second->Value.DurationSeconds, Value.DurationSeconds);
		TestTrue(TEXT("Same StopReason"), Second->Value.StopReason == Value.StopReason);
		TestTrue(TEXT("Same Warnings"), Second->Value.Warnings == Value.Warnings);
	});

	It("RecordViewportUsesRequestedReason", [this]()
	{
		const FRecordingResultPtr Result = MakeRecordingResult();
		Recorder().Record(MakeOptions(), 0.3f, Result.Get());
		Advance(0.5, 30);
		WaitSettled(Result.Get());
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(TEXT("StopReason is Requested"), Result->Value.StopReason == ESceneCaptureRecordingStopReason::Requested);
	});

	It("ViewportClosedFinalizes", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		Source->bAlive = false;
		Advance(1.0 / 60.0, 1);
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(TEXT("StopReason is ViewportClosed"), Result->Value.StopReason == ESceneCaptureRecordingStopReason::ViewportClosed);
		TestTrue(TEXT("The source was stopped"), Source->bStopped);
	});

	It("ClosedAndStopSameTickSettleOnce", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const FRecordingResultPtr ResultA = MakeRecordingResult();
		const FRecordingResultPtr ResultB = MakeRecordingResult();
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> ListenerA = ListenTo(ResultA.Get());
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> ListenerB = ListenTo(ResultB.Get());
		Source->bAlive = false;
		Recorder().Stop(Id, ResultA.Get());
		Recorder().Stop(Id, ResultB.Get());
		WaitSettled(ResultA.Get());
		WaitSettled(ResultB.Get());
		// Further ticks must not complete either again.
		Advance(0.1, 6);

		TestEqual(TEXT("A completed once"), ListenerA->CompletedCount, 1);
		TestEqual(TEXT("B completed once"), ListenerB->CompletedCount, 1);
		TestTrue(TEXT("A has no error"), ResultA->Error.IsEmpty());
		TestTrue(TEXT("B has no error"), ResultB->Error.IsEmpty());
		TestTrue(TEXT("A and B carry the same StopReason"), ResultA->Value.StopReason == ResultB->Value.StopReason);
		TestEqual(TEXT("A and B name the same file"), ResultA->Value.FilesystemPath, ResultB->Value.FilesystemPath);
		AddInfo(FString::Printf(TEXT("Resolved StopReason: %s"), *UEnum::GetValueAsString(ResultA->Value.StopReason)));
	});

	It("RecordDurationAndViewportClosedSameTickSettleOnce", [this]()
	{
		const FRecordingResultPtr Result = MakeRecordingResult();
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> Listener = ListenTo(Result.Get());
		Recorder().Record(MakeOptions(), 0.2f, Result.Get());
		Advance(0.19, 11);
		TestFalse(TEXT("Not complete before the duration"), Result->bIsComplete);
		Source->bAlive = false;
		Advance(0.02, 1);
		WaitSettled(Result.Get());
		Advance(0.1, 6);

		TestEqual(TEXT("Completed once"), Listener->CompletedCount, 1);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		// Tick checks the viewport before the duration limit, so a tick that sees both reports the closed viewport.
		TestTrue(FString::Printf(TEXT("StopReason is ViewportClosed (got %s)"), *UEnum::GetValueAsString(Result->Value.StopReason)),
			Result->Value.StopReason == ESceneCaptureRecordingStopReason::ViewportClosed);
	});

	It("EnginePreExitStopsCaptureAndKeepsFile", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const int32 RequestsBeforeExit = Source->Requests;
		Recorder().HandleEnginePreExitForTesting();
		TestTrue(TEXT("The source is stopped at once, before any later tick"), Source->bStopped);
		const TOptional<FSceneCaptureRecordingStatus> Status = Recorder().GetActiveStatus();
		TestFalse(TEXT("No longer capturing"), Status.IsSet() && Status->bActive);

		// What module shutdown does next: it only ticks the encoder to its end.
		Advance(0.1, 6);
		TestEqual(TEXT("No frame requested after pre-exit"), Source->Requests, RequestsBeforeExit);
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(TEXT("StopReason is Requested"), Result->Value.StopReason == ESceneCaptureRecordingStopReason::Requested);
		TestTrue(TEXT("FrameCount > 0"), Result->Value.FrameCount > 0);
		TestTrue(TEXT("The file exists"), IFileManager::Get().FileExists(*Result->Value.FilesystemPath));
	});

	It("OptsOutOfCPUThrottlingUntilSettled", [this]()
	{
		if (!GIsEditor)
		{
			AddInfo(TEXT("Skipped: CPU throttling is an editor setting."));
			return;
		}
		TestFalse(TEXT("No opt-out before a recording"), Recorder().IsCPUThrottlingOptOutRegisteredForTesting());
		const FGuid Id = StartRecording(MakeOptions());
		TestTrue(TEXT("The opt-out is registered while capturing"), Recorder().IsCPUThrottlingOptOutRegisteredForTesting());
		Advance(0.2, 12);
		const FRecordingResultPtr Result = MakeRecordingResult();
		Recorder().Stop(Id, Result.Get());
		TestTrue(TEXT("The opt-out stays registered while finalizing"), Result->bIsComplete || Recorder().IsCPUThrottlingOptOutRegisteredForTesting());
		WaitSettled(Result.Get());
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestFalse(TEXT("The opt-out is gone once the recording settles"), Recorder().IsCPUThrottlingOptOutRegisteredForTesting());

		StartRecording(MakeOptions());
		TestTrue(TEXT("A second recording registers the opt-out again"), Recorder().IsCPUThrottlingOptOutRegisteredForTesting());
		Recorder().HandleEnginePreExitForTesting();
		TestFalse(TEXT("Engine pre-exit removes the opt-out"), Recorder().IsCPUThrottlingOptOutRegisteredForTesting());
	});

	It("UserCancelDiscardsAndErrors", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		Recorder().CancelFromUser();
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("Error '%s' says canceled"), *Result->Error), Result->Error.Contains(TEXT("canceled")));
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No .mp4 or .partial left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as CanceledByUser"), Listed->StopReason == ESceneCaptureRecordingStopReason::CanceledByUser);
			TestFalse(TEXT("Listed without a Result"), Listed->Result.IsSet());
			TestEqual(TEXT("Listed Error matches the Stop error"), Listed->Error, Result->Error);
		}
	});

	It("UserStopThenCancelWhileFinalizing", [this]()
	{
		WriterState->WriteGate = FPlatformProcess::GetSynchEventFromPool(true);
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		Recorder().StopFromUser();
		Advance(1.0 / 60.0, 1);
		const TOptional<FSceneCaptureRecordingStatus> Finalizing = Recorder().GetActiveStatus();
		TestTrue(TEXT("Finalizing after the user's Stop"), Finalizing.IsSet() && Finalizing->bFinalizing && !Finalizing->bActive);

		Recorder().CancelFromUser();
		const FRecordingResultPtr Result = MakeRecordingResult();
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> Listener = ListenTo(Result.Get());
		Recorder().Stop(Id, Result.Get());
		// The discard is requested while the writer is still held, so the gate cannot let it finalize first.
		Recorder().TickForTesting();
		OpenWriteGate();
		WaitSettled(Result.Get());
		Advance(0.1, 6);

		TestTrue(FString::Printf(TEXT("Error '%s' says canceled"), *Result->Error), Result->Error.Contains(TEXT("canceled")));
		TestEqual(TEXT("Completed once"), Listener->CompletedCount, 1);
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No .mp4 or .partial left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as CanceledByUser"), Listed->StopReason == ESceneCaptureRecordingStopReason::CanceledByUser);
		}
	});

	It("CancelAfterFinalizeBeforeSettleDiscards", [this]()
	{
		WriterState->WriteGate = FPlatformProcess::GetSynchEventFromPool(true);
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const FRecordingResultPtr Result = MakeRecordingResult();
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> Listener = ListenTo(Result.Get());
		Recorder().Stop(Id, Result.Get());
		// Stops capture; the gate keeps the worker from finishing inside this tick.
		Recorder().TickForTesting();
		OpenWriteGate();
		if (!WaitForWorker(TEXT("the worker to finalize"), [this]() { return IsActiveEncoderFinalized(); }))
		{
			return;
		}
		TestFalse(TEXT("Not delivered before the next tick"), Result->bIsComplete);
		Recorder().CancelFromUser();
		Recorder().TickForTesting();

		TestTrue(TEXT("Delivered on that tick"), Result->bIsComplete);
		TestEqual(TEXT("Completed once"), Listener->CompletedCount, 1);
		TestTrue(FString::Printf(TEXT("Error '%s' is the cancel error"), *Result->Error),
			Result->Error.StartsWith(TEXT("The user canceled this recording and it was discarded.")));
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No file left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as CanceledByUser"), Listed->StopReason == ESceneCaptureRecordingStopReason::CanceledByUser);
			TestFalse(TEXT("Listed without a Result"), Listed->Result.IsSet());
		}
	});

	It("UndeletableFileAfterCancelIsReportedWithItsPath", [this]()
	{
		UE::MediaToolsetVideo::FVideoRecording::SetDeleteFileForTesting([](const FString&)
		{
			return false;
		});
		WriterState->FinalizeGate = FPlatformProcess::GetSynchEventFromPool(true);
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		Recorder().StopFromUser();
		Recorder().TickForTesting();
		if (!WaitForWorker(TEXT("the worker to enter Finalize"), [this]() { return WriterState->bFinalizeEntered.load(); }))
		{
			return;
		}
		// Discards while Finalize runs, so the worker finalizes, then fails to delete.
		Recorder().CancelFromUser();
		Recorder().TickForTesting();
		OpenWriteGate();
		const FRecordingResultPtr Result = StopAndWait(Id);

		const TArray<FString> Files = ListDirectory();
		if (!TestEqual(FString::Printf(TEXT("Only the undeleted .mp4 is left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 1))
		{
			return;
		}
		TestTrue(FString::Printf(TEXT("Error '%s' names %s"), *Result->Error, *Files[0]), Result->Error.Contains(Files[0]));
		TestTrue(FString::Printf(TEXT("Error '%s' says it is still on disk"), *Result->Error), Result->Error.Contains(TEXT("still on disk")));
		TestFalse(FString::Printf(TEXT("Error '%s' does not claim it was discarded"), *Result->Error), Result->Error.Contains(TEXT("and it was discarded")));
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as CanceledByUser"), Listed->StopReason == ESceneCaptureRecordingStopReason::CanceledByUser);
		}
	});

	It("ListenerShutdownDuringSettleDoesNotCrash", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const FRecordingResultPtr Result = MakeRecordingResult();
		const TStrongObjectPtr<USceneCaptureRecordingTestListener> Listener = ListenTo(Result.Get());
		bool bShutDown = false;
		Listener->OnCompleted = [this, &bShutDown]()
		{
			// While the tracker still lists the settled request, which Shutdown cancels.
			Recorder().Shutdown();
			bShutDown = true;
		};
		Recorder().Stop(Id, Result.Get());
		WaitSettled(Result.Get());
		Listener->OnCompleted = nullptr;
		TestTrue(TEXT("The listener shut the recorder down"), bShutDown);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestEqual(TEXT("Completed once"), Listener->CompletedCount, 1);
		Recorder().Initialize();
		TestTrue(TEXT("Start works again after Initialize"), StartRecording(MakeOptions()).IsValid());
	});

	It("FileNamesAreUniqueForTheSameTime", [this]()
	{
		const FDateTime Time(2026, 10, 19, 12, 34, 56);
		const FGuid FirstId = FGuid::NewGuid();
		const FString First = SceneCaptureRecording::MakeRecordingFileName(Time, FirstId);
		const FString Second = SceneCaptureRecording::MakeRecordingFileName(Time, FGuid::NewGuid());
		TestNotEqual(TEXT("Two recordings at one time get different names"), First, Second);
		TestTrue(FString::Printf(TEXT("'%s' keeps the Viewport_<time>_ prefix and ends in the recording's id"), *First),
			First.StartsWith(TEXT("Viewport_20261019-123456_")) && First.EndsWith(FirstId.ToString(EGuidFormats::Base36Encoded) + TEXT(".mp4")));
	});

	It("OwnerSidecarLivesWithThePartial", [this]()
	{
		WriterState->WriteGate = FPlatformProcess::GetSynchEventFromPool(true);
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const TArray<FString> WhileRecording = ListDirectory();
		const int32 Owners = WhileRecording.FilterByPredicate([](const FString& Name)
		{
			return Name.EndsWith(TEXT(".mp4.partial.owner"));
		}).Num();
		TestEqual(FString::Printf(TEXT("One owner sidecar while recording (%s)"), *FString::Join(WhileRecording, TEXT(", "))), Owners, 1);
		OpenWriteGate();
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		const TArray<FString> After = ListDirectory();
		TestEqual(FString::Printf(TEXT("Only the .mp4 is left (%s)"), *FString::Join(After, TEXT(", "))), After.Num(), 1);
	});

	It("ZeroFramesIsError", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("Error '%s' says no frames were presented"), *Result->Error), Result->Error.Contains(TEXT("presented no frames")));
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No file left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as Error"), Listed->StopReason == ESceneCaptureRecordingStopReason::Error);
			TestFalse(TEXT("Listed without a Result"), Listed->Result.IsSet());
			TestEqual(TEXT("Listed Error matches the Stop error"), Listed->Error, Result->Error);
		}
	});

	It("UnsupportedWriterFailsStartNamingCause", [this]()
	{
		const FString Cause = TEXT("Windows Media Foundation is not installed on this system (fake.dll is missing).");
		UE::MediaToolsetVideo::FVideoRecording::SetUnsupportedErrorForTesting(Cause);
		const FString Error = StartError(MakeOptions());
		TestTrue(FString::Printf(TEXT("Start error '%s' names the cause"), *Error), Error.Contains(TEXT("fake.dll")));
		TestFalse(TEXT("Start error is not the zero-frames error"), Error.Contains(TEXT("presented no frames")));

		const FRecordingResultPtr Result = MakeRecordingResult();
		Recorder().Record(MakeOptions(), 1.f, Result.Get());
		TestTrue(TEXT("RecordViewport completes at once"), Result->bIsComplete);
		TestTrue(FString::Printf(TEXT("RecordViewport error '%s' names the cause"), *Result->Error), Result->Error.Contains(TEXT("fake.dll")));

		TestEqual(TEXT("No source was created, so no indicator or capture started"), SourcesCreated, 0);
		TestEqual(TEXT("No recording is listed"), Recorder().List().Num(), 0);
		TestFalse(TEXT("No recording is active"), Recorder().GetActiveStatus().IsSet());
		TestEqual(TEXT("No writer was opened"), WriterState->Opens.load(), 0);
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No file written (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
	});

	It("FirstWriteFailureIsReportedNotZeroFrames", [this]()
	{
		WriterState->bFailWrites = true;
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.2, 12);
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("Stop error '%s' carries the write failure"), *Result->Error), Result->Error.Contains(TEXT("fake write failure")));
		TestFalse(FString::Printf(TEXT("Stop error '%s' is not the zero-frames error"), *Result->Error), Result->Error.Contains(TEXT("no frames")));
		TestTrue(TEXT("The writer was given a frame"), WriterState->Writes.load() > 0);
		const TArray<FString> Files = ListDirectory();
		TestEqual(FString::Printf(TEXT("No file left (%s)"), *FString::Join(Files, TEXT(", "))), Files.Num(), 0);
		if (const TOptional<FSceneCaptureRecordingStatus> Listed = FindListed(Id))
		{
			TestTrue(TEXT("Listed as Error"), Listed->StopReason == ESceneCaptureRecordingStopReason::Error);
			TestFalse(TEXT("Listed without a Result"), Listed->Result.IsSet());
			TestEqual(TEXT("Listed Error matches the Stop error"), Listed->Error, Result->Error);
		}
	});

	It("FrameRateThroughRegistryJson", [this]()
	{
		UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		if (!TestNotNull(TEXT("Registry"), Registry))
		{
			return;
		}
		struct FCase
		{
			const TCHAR* Name;
			const TCHAR* Json;
			int32 MinRequests;
			int32 MaxRequests;
		};
		// 60 ticks over one second: 15 fps gives 15 or 16 requests, 0 gives one per tick. The registry's JSON import
		// skips a null struct member, so null is the default like an omitted field, not a way to ask for every frame.
		const FCase Cases[] = {
			{ TEXT("FrameRate omitted"), TEXT(R"json({"Options":{"Source":"GameViewport","MaxDurationSeconds":60}})json"), 15, 16 },
			{ TEXT("FrameRate null"), TEXT(R"json({"Options":{"Source":"GameViewport","MaxDurationSeconds":60,"FrameRate":null}})json"), 15, 16 },
			{ TEXT("FrameRate 0"), TEXT(R"json({"Options":{"Source":"GameViewport","MaxDurationSeconds":60,"FrameRate":0}})json"), 60, 60 },
		};
		for (const FCase& Case : Cases)
		{
			Source->Requests = 0;
			const TValueOrError<FString, FString> Started = Registry->ExecuteTool(TEXT("SceneCaptureToolset.SceneCaptureToolset.StartViewportRecording"), Case.Json).Get();
			if (!TestTrue(FString::Printf(TEXT("%s: the call succeeds (error: '%s')"), Case.Name, Started.HasError() ? *Started.GetError() : TEXT("")), Started.HasValue()))
			{
				continue;
			}
			AddInfo(FString::Printf(TEXT("%s: %s"), Case.Name, *Started.GetValue()));
			Advance(1.0, 60);
			TestTrue(FString::Printf(TEXT("%s: %d requests in [%d, %d]"), Case.Name, Source->Requests, Case.MinRequests, Case.MaxRequests),
				Source->Requests >= Case.MinRequests && Source->Requests <= Case.MaxRequests);
			Recorder().ResetForTesting();
		}
	});

	It("DiskFloorStopsAndKeeps", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.5, 30);
		FakeFreeBytes = static_cast<uint64>(512) * 1024 * 1024;
		Advance(1.1, 66);
		const TOptional<FSceneCaptureRecordingStatus> Status = Recorder().GetActiveStatus();
		TestFalse(TEXT("No longer capturing"), Status.IsSet() && Status->bActive);
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(TEXT("StopReason is DiskSpace"), Result->Value.StopReason == ESceneCaptureRecordingStopReason::DiskSpace);
		TestTrue(TEXT("The file exists"), IFileManager::Get().FileExists(*Result->Value.FilesystemPath));
	});

	It("DiskFloorRejectsStart", [this]()
	{
		FakeFreeBytes = static_cast<uint64>(10) * 1024 * 1024;
		const FString Error = StartError(MakeOptions());
		TestTrue(FString::Printf(TEXT("Error '%s' names the free space"), *Error), Error.Contains(TEXT("10 MB")));
	});

	It("ValidatesOptions", [this]()
	{
		{
			FSceneCaptureRecordingOptions Options = MakeOptions();
			Options.MaxResolution = 0;
			const FString Error = StartError(Options);
			TestTrue(FString::Printf(TEXT("MaxResolution 0: '%s'"), *Error), Error.Contains(TEXT("MaxResolution")));
		}
		for (const float FrameRate : { -5.f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
		{
			FSceneCaptureRecordingOptions Options = MakeOptions();
			Options.FrameRate = FrameRate;
			const FString Error = StartError(Options);
			TestTrue(FString::Printf(TEXT("FrameRate %g: '%s'"), FrameRate, *Error), Error.Contains(TEXT("FrameRate")));
		}
		for (const float MaxDurationSeconds : { 0.f, -1.f, std::numeric_limits<float>::infinity() })
		{
			FSceneCaptureRecordingOptions Options = MakeOptions();
			Options.MaxDurationSeconds = MaxDurationSeconds;
			const FString Error = StartError(Options);
			TestTrue(FString::Printf(TEXT("MaxDurationSeconds %g: '%s'"), MaxDurationSeconds, *Error), Error.Contains(TEXT("MaxDurationSeconds")));
		}
		{
			const FRecordingResultPtr Result = MakeRecordingResult();
			Recorder().Record(MakeOptions(), 0.f, Result.Get());
			TestTrue(TEXT("Record with DurationSeconds 0 completes at once"), Result->bIsComplete);
			TestTrue(FString::Printf(TEXT("DurationSeconds 0: '%s'"), *Result->Error), Result->Error.Contains(TEXT("DurationSeconds")));
		}
		{
			Source->Size = FIntPoint(1, 1);
			const FString Error = StartError(MakeOptions());
			TestTrue(FString::Printf(TEXT("1x1 source: '%s'"), *Error), Error.Contains(TEXT("too small to encode")));
		}
		TestEqual(TEXT("No failed Start left a recording behind"), Recorder().List().Num(), 0);

		// World validation belongs to the real source, so it is exercised there directly.
		{
			FSceneCaptureRecordingOptions Options = MakeOptions();
			FIntPoint OutputSize;
			FString Error;
			const TUniquePtr<SceneCaptureRecording::IRecordingFrameSource> Created = SceneCaptureRecording::CreateViewportFrameSource(Options, OutputSize, Error);
			TestFalse(TEXT("Null World creates no source"), Created.IsValid());
			TestTrue(FString::Printf(TEXT("Null World: '%s'"), *Error), Error.Contains(TEXT("World is null")));
		}
		if (IConsoleVariable* FrameLatencyCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("framegrabber.framelatency")))
		{
			const int32 PreviousLatency = FrameLatencyCVar->GetInt();
			FrameLatencyCVar->Set(1, ECVF_SetByCode);
			FSceneCaptureRecordingOptions Options = MakeOptions();
			FIntPoint OutputSize;
			FString Error;
			const TUniquePtr<SceneCaptureRecording::IRecordingFrameSource> Created = SceneCaptureRecording::CreateViewportFrameSource(Options, OutputSize, Error);
			FrameLatencyCVar->Set(PreviousLatency, ECVF_SetByCode);
			TestFalse(TEXT("Frame latency creates no source"), Created.IsValid());
			TestTrue(FString::Printf(TEXT("Frame latency: '%s'"), *Error), Error.Contains(TEXT("framegrabber.framelatency")));
		}
		else
		{
			AddError(TEXT("framegrabber.framelatency is not registered."));
		}
		UWorld* EditorWorld = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Editor && Context.World())
			{
				EditorWorld = Context.World();
				break;
			}
		}
		if (EditorWorld)
		{
			FSceneCaptureRecordingOptions Options = MakeOptions();
			Options.World = EditorWorld;
			FIntPoint OutputSize;
			FString Error;
			const TUniquePtr<SceneCaptureRecording::IRecordingFrameSource> Created = SceneCaptureRecording::CreateViewportFrameSource(Options, OutputSize, Error);
			TestFalse(TEXT("Editor World creates no source"), Created.IsValid());
			TestTrue(FString::Printf(TEXT("Editor World: '%s'"), *Error), Error.Contains(TEXT("PIE or Game")) && Error.Contains(TEXT("Editor")));
		}
		else
		{
			AddInfo(TEXT("No Editor world in this session; the Editor-world case was skipped."));
		}
	});

	It("ClampsAndWarns", [this]()
	{
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.MaxDurationSeconds = 100000.f;
		const FGuid Id = StartRecording(Options);
		Advance(0.2, 12);
		const FRecordingResultPtr Result = StopAndWait(Id);
		const FString Warnings = JoinWarnings(Result->Value.Warnings);
		TestTrue(FString::Printf(TEXT("Warnings '%s' report the duration clamp"), *Warnings),
			Warnings.Contains(TEXT("clamped to 600")) && Warnings.Contains(TEXT("r.SceneCaptureToolset.MaxRecordingSeconds")));

		TArray<FString> SizeWarnings;
		const FIntPoint Clamped = SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(8000, 4000), 6000, 4096, SizeWarnings);
		TestTrue(FString::Printf(TEXT("Clamped to the cvar: %s"), *Clamped.ToString()), Clamped == FIntPoint(4096, 2048));
		TestEqual(TEXT("One clamp warning"), CountOccurrences(SizeWarnings, TEXT("r.SceneCaptureToolset.MaxResolution")), 1);

		TArray<FString> NoWarnings;
		TestTrue(TEXT("Odd sizes round down to even"), SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(1001, 501), 1280, 4096, NoWarnings) == FIntPoint(1000, 500));
		TestTrue(TEXT("Never upscaled"), SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(640, 360), 1280, 4096, NoWarnings) == FIntPoint(640, 360));
		TestTrue(TEXT("Scaled to MaxResolution, keeping aspect"), SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(1920, 1080), 1280, 4096, NoWarnings) == FIntPoint(1280, 720));
		TestEqual(TEXT("The caller's own MaxResolution is not a warning"), NoWarnings.Num(), 0);

		// 4096x2560 fits the 4096 long edge but not the 2304 short edge: 4096 * 2304 / 2560 = 3686.4, so 3686x2304.
		TArray<FString> EncoderWarnings;
		const FIntPoint Fitted = SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(4096, 2560), 4096, 4096, EncoderWarnings);
		TestTrue(FString::Printf(TEXT("Fitted inside 4096x2304: %s"), *Fitted.ToString()), Fitted == FIntPoint(3686, 2304));
		TestEqual(FString::Printf(TEXT("One encoder warning in '%s'"), *JoinWarnings(EncoderWarnings)), EncoderWarnings.Num(), 1);
		TestTrue(TEXT("The warning names both sizes and the encoder maximum"), EncoderWarnings.Num() == 1
			&& EncoderWarnings[0].Contains(TEXT("4096x2560")) && EncoderWarnings[0].Contains(TEXT("3686x2304")) && EncoderWarnings[0].Contains(TEXT("4096x2304")));
		TArray<FString> PortraitWarnings;
		const FIntPoint Portrait = SceneCaptureRecording::ComputeRecordingOutputSize(FIntPoint(2560, 4096), 4096, 4096, PortraitWarnings);
		TestTrue(FString::Printf(TEXT("Portrait fitted inside 2304x4096: %s"), *Portrait.ToString()), Portrait == FIntPoint(2304, 3686));
	});

	It("SourceWarningsReachResult", [this]()
	{
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.1, 6);
		Source->PendingWarnings.Add(TEXT("fake source warning"));
		Advance(0.1, 6);
		const FRecordingResultPtr Result = StopAndWait(Id);
		TestEqual(FString::Printf(TEXT("Warning appears once in '%s'"), *JoinWarnings(Result->Value.Warnings)),
			CountOccurrences(Result->Value.Warnings, TEXT("fake source warning")), 1);
	});

	It("WriterWarningsReachResult", [this]()
	{
		const FString GapWarning = TEXT("A 312.4 s gap with no new frames at 18.2 s in the video was shortened to 5 s (r.MediaToolsetVideo.FfmpegMaxGapFillSeconds).");
		WriterState->WarningAfterFirstWrite = GapWarning;
		const FGuid Id = StartRecording(MakeOptions());
		Advance(0.1, 6);
		const FRecordingResultPtr Result = StopAndWait(Id);
		if (!TestTrue(TEXT("Saved"), Result.IsValid() && Result->Error.IsEmpty()))
		{
			return;
		}
		TestTrue(TEXT("Frames were written"), WriterState->Writes.load() > 0);
		TestEqual(FString::Printf(TEXT("The writer's warning appears once in '%s'"), *JoinWarnings(Result->Value.Warnings)),
			CountOccurrences(Result->Value.Warnings, GapWarning), 1);
	});

	It("ShortenedFileReportsItsOwnDuration", [this]()
	{
		// The same recording twice, the second from a writer that cut 2 s from a gap, so only that differs.
		const auto Record = [this](double ShortenedSeconds) -> FRecordingResultPtr
		{
			WriterState->ShortenedSeconds = ShortenedSeconds;
			const FGuid Id = StartRecording(MakeOptions());
			Advance(5.0, 50);
			return StopAndWait(Id);
		};
		const FRecordingResultPtr Full = Record(0.0);
		const FRecordingResultPtr Shortened = Record(2.0);
		if (!TestTrue(TEXT("Both saved"), Full->Error.IsEmpty() && Shortened->Error.IsEmpty()))
		{
			return;
		}
		const FSceneCaptureRecordingResult& FullValue = Full->Value;
		const FSceneCaptureRecordingResult& ShortenedValue = Shortened->Value;
		TestEqual(TEXT("The same frames were written"), ShortenedValue.FrameCount, FullValue.FrameCount);
		TestTrue(FString::Printf(TEXT("The unshortened recording lasts over 2 s (%.3f)"), FullValue.DurationSeconds), FullValue.DurationSeconds > 2.0);
		TestEqual(TEXT("DurationSeconds is 2 s lower"), ShortenedValue.DurationSeconds, FullValue.DurationSeconds - 2.0, 1e-6);
		TestEqual(TEXT("AchievedFrameRate is FrameCount over the file's duration"), ShortenedValue.AchievedFrameRate,
			ShortenedValue.FrameCount / ShortenedValue.DurationSeconds, 1e-6);
	});

	It("DroppedFramesReported", [this]()
	{
		// Zero drops the budget to its two-frame floor.
		IConsoleVariable* BudgetCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MediaToolsetVideo.RecordingQueueBudgetMB"));
		if (!TestNotNull(TEXT("Budget cvar exists"), BudgetCVar))
		{
			return;
		}
		const int32 PreviousBudget = BudgetCVar->GetInt();
		BudgetCVar->Set(0, ECVF_SetByCode);

		WriterState->WriteGate = FPlatformProcess::GetSynchEventFromPool(true);
		FSceneCaptureRecordingOptions Options = MakeOptions();
		Options.FrameRate = 0.f;
		const FGuid Id = StartRecording(Options);
		Advance(1.0, 60);
		BudgetCVar->Set(PreviousBudget, ECVF_SetByCode);
		OpenWriteGate();
		const FRecordingResultPtr Result = StopAndWait(Id);

		const FSceneCaptureRecordingResult& Value = Result->Value;
		TestTrue(FString::Printf(TEXT("No error ('%s')"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(FString::Printf(TEXT("DroppedFrameCount %d > 0"), Value.DroppedFrameCount), Value.DroppedFrameCount > 0);
		TestEqual(TEXT("Written plus dropped covers all 60"), Value.FrameCount + Value.DroppedFrameCount, 60);
		const FString Warnings = JoinWarnings(Value.Warnings);
		TestTrue(FString::Printf(TEXT("Warnings '%s' name the drops and the budget cvar"), *Warnings),
			Warnings.Contains(TEXT("dropped")) && Warnings.Contains(TEXT("r.MediaToolsetVideo.RecordingQueueBudgetMB")));
	});

	It("UnknownIdErrors", [this]()
	{
		const FRecordingResultPtr Result = MakeRecordingResult();
		// What an id from an earlier editor session looks like now: one no recording in this session has.
		const FGuid StaleId = FGuid::NewGuid();
		Recorder().Stop(StaleId, Result.Get());
		TestTrue(TEXT("Completes at once"), Result->bIsComplete);
		TestTrue(FString::Printf(TEXT("Error '%s' names the id and ListViewportRecordings"), *Result->Error),
			Result->Error.Contains(StaleId.ToString(EGuidFormats::DigitsWithHyphens)) && Result->Error.Contains(TEXT("ListViewportRecordings")));
	});
}

BEGIN_DEFINE_SPEC(FSceneCaptureEditorViewportIdsSpec, "AIAssistant.Toolsets.SceneCaptureToolset.EditorViewportIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FSceneCaptureEditorViewportIdsSpec)

void FSceneCaptureEditorViewportIdsSpec::Define()
{
	// Shared ints stand in for viewport widgets: the map only holds and compares weak pointers.
	It("ReusesIdForSameWidget", [this]()
	{
		SceneCaptureRecording::TEditorViewportIds<int32> Ids;
		const TSharedRef<int32> First = MakeShared<int32>(1);
		const TSharedRef<int32> Second = MakeShared<int32>(2);
		const FGuid FirstId = Ids.FindOrAdd(First);
		const FGuid SecondId = Ids.FindOrAdd(Second);
		TestTrue(TEXT("Ids are set"), FirstId.IsValid() && SecondId.IsValid());
		TestNotEqual(TEXT("Two widgets get different ids"), FirstId, SecondId);
		TestEqual(TEXT("The same widget keeps its id"), Ids.FindOrAdd(First), FirstId);
		TestEqual(TEXT("No duplicate entry"), Ids.Num(), 2);
		TestTrue(TEXT("Find returns the widget"), Ids.Find(SecondId).Get() == &Second.Get());
	});

	It("PrunesDeadEntry", [this]()
	{
		SceneCaptureRecording::TEditorViewportIds<int32> Ids;
		TSharedPtr<int32> Closed = MakeShared<int32>(1);
		const FGuid ClosedId = Ids.FindOrAdd(Closed.ToSharedRef());
		Closed.Reset();
		TestFalse(TEXT("A closed widget's id finds nothing"), Ids.Find(ClosedId).IsValid());
		TestEqual(TEXT("The dead entry is pruned"), Ids.Num(), 0);
		const TSharedRef<int32> Opened = MakeShared<int32>(2);
		const FGuid OpenedId = Ids.FindOrAdd(Opened);
		TestNotEqual(TEXT("A new widget never takes a closed widget's id"), OpenedId, ClosedId);
	});

	It("ReportsUnknownIdAsMissing", [this]()
	{
		SceneCaptureRecording::TEditorViewportIds<int32> Ids;
		const TSharedRef<int32> Widget = MakeShared<int32>(1);
		Ids.FindOrAdd(Widget);
		TestFalse(TEXT("An id never assigned finds nothing"), Ids.Find(FGuid::NewGuid()).IsValid());
		TestFalse(TEXT("An unset id finds nothing"), Ids.Find(FGuid()).IsValid());
	});
}

BEGIN_DEFINE_SPEC(FSceneCaptureRecordingRetentionSpec, "AIAssistant.Toolsets.SceneCaptureToolset.RecordingRetention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
	FString Directory;

	/** Writes Bytes bytes to Name, stamped HoursAfterBase after a fixed base time; returns the full path. */
	FString MakeFile(const FString& Name, int32 Bytes, int32 HoursAfterBase)
	{
		const FString Path = FPaths::Combine(Directory, Name);
		TArray<uint8> Data;
		Data.SetNumZeroed(Bytes);
		TestTrue(FString::Printf(TEXT("Wrote %s"), *Name), FFileHelper::SaveArrayToFile(Data, *Path));
		TestTrue(FString::Printf(TEXT("Stamped %s"), *Name), IFileManager::Get().SetTimeStamp(*Path, FDateTime(2026, 1, 1) + FTimespan::FromHours(HoursAfterBase)));
		return Path;
	}

	bool Exists(const FString& Path) const
	{
		return IFileManager::Get().FileExists(*Path);
	}
END_DEFINE_SPEC(FSceneCaptureRecordingRetentionSpec)

void FSceneCaptureRecordingRetentionSpec::Define()
{
	BeforeEach([this]()
	{
		Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("SceneCaptureRetentionTests"),
			FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*Directory, true);
	});

	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	});

	It("DeletesOldestUntilUnderBudget", [this]()
	{
		const FString A = MakeFile(TEXT("Viewport_A.mp4"), 100, 0);
		const FString B = MakeFile(TEXT("Viewport_B.mp4"), 100, 1);
		const FString C = MakeFile(TEXT("Viewport_C.mp4"), 100, 2);
		const UE::SceneCaptureToolset::Recording::FRetentionOutcome Outcome = UE::SceneCaptureToolset::Recording::PruneRecordings(Directory, 250, C);
		TestFalse(TEXT("A deleted"), Exists(A));
		TestTrue(TEXT("B kept"), Exists(B));
		TestTrue(TEXT("C kept"), Exists(C));
		TestEqual(TEXT("One deletion reported"), Outcome.DeletedFiles.Num(), 1);
		TestEqual(TEXT("TotalBytesAfter"), Outcome.TotalBytesAfter, static_cast<int64>(200));
		TestFalse(TEXT("Kept file is within budget"), Outcome.bKeptFileExceedsBudget);
	});

	It("KeepsOversizedNewest", [this]()
	{
		const FString Older1 = MakeFile(TEXT("Viewport_1.mp4"), 100, 0);
		const FString Older2 = MakeFile(TEXT("Viewport_2.mp4"), 100, 1);
		const FString Kept = MakeFile(TEXT("Viewport_3.mp4"), 500, 2);
		const UE::SceneCaptureToolset::Recording::FRetentionOutcome Outcome = UE::SceneCaptureToolset::Recording::PruneRecordings(Directory, 300, Kept);
		TestFalse(TEXT("Older 1 deleted"), Exists(Older1));
		TestFalse(TEXT("Older 2 deleted"), Exists(Older2));
		TestTrue(TEXT("Kept file remains"), Exists(Kept));
		TestTrue(FString::Printf(TEXT("Deleted oldest first: %s"), *FString::Join(Outcome.DeletedFiles, TEXT(", "))), Outcome.DeletedFiles == TArray<FString>{ Older1, Older2 });
		TestTrue(TEXT("bKeptFileExceedsBudget"), Outcome.bKeptFileExceedsBudget);
	});

	It("IgnoresForeignAndPartial", [this]()
	{
		const FString Notes = MakeFile(TEXT("notes.mp4"), 100, 0);
		const FString Partial = MakeFile(TEXT("Viewport_X.mp4.partial"), 100, 1);
		const FString Text = MakeFile(TEXT("Viewport_Y.txt"), 100, 2);
		const UE::SceneCaptureToolset::Recording::FRetentionOutcome Outcome = UE::SceneCaptureToolset::Recording::PruneRecordings(Directory, 0, FString());
		TestTrue(TEXT("notes.mp4 survives"), Exists(Notes));
		TestTrue(TEXT("Viewport_X.mp4.partial survives"), Exists(Partial));
		TestTrue(TEXT("Viewport_Y.txt survives"), Exists(Text));
		TestEqual(TEXT("Nothing deleted"), Outcome.DeletedFiles.Num(), 0);
		TestEqual(TEXT("None of them counts"), Outcome.TotalBytesAfter, static_cast<int64>(0));
	});

	It("SweepDeletesOnlyStaleViewportPartials", [this]()
	{
		const FString A = MakeFile(TEXT("Viewport_A.mp4.partial"), 100, 0);
		const FString B = MakeFile(TEXT("Viewport_B.mp4.partial"), 100, 1);
		const FString C = MakeFile(TEXT("Viewport_C.mp4"), 100, 2);
		const FString Notes = MakeFile(TEXT("notes.mp4.partial"), 100, 3);
		const FString Other = MakeFile(TEXT("Other.txt"), 100, 4);
		TArray<FString> Deleted = UE::SceneCaptureToolset::Recording::SweepStalePartialRecordings(Directory);
		Deleted.Sort();
		TestFalse(TEXT("Viewport_A.mp4.partial deleted"), Exists(A));
		TestFalse(TEXT("Viewport_B.mp4.partial deleted"), Exists(B));
		TestTrue(TEXT("Viewport_C.mp4 survives"), Exists(C));
		TestTrue(TEXT("notes.mp4.partial survives"), Exists(Notes));
		TestTrue(TEXT("Other.txt survives"), Exists(Other));
		TestTrue(FString::Printf(TEXT("Returned exactly A and B: %s"), *FString::Join(Deleted, TEXT(", "))), Deleted == TArray<FString>{ A, B });
	});

	It("SweepKeepsRecentAndOpenPartials", [this]()
	{
		// The video writer opens with delete sharing, so recency is what protects a live recording in another
		// editor; a just-written file stands in for it.
		const FString Recent = FPaths::Combine(Directory, TEXT("Viewport_Recent.mp4.partial"));
		TestTrue(TEXT("Wrote Viewport_Recent.mp4.partial"), FFileHelper::SaveStringToFile(TEXT("x"), *Recent));

		// IFileManager's writer denies delete sharing, which exercises the refused-delete path on a stale file.
		const FString Held = MakeFile(TEXT("Viewport_Held.mp4.partial"), 100, 0);
		const TUniquePtr<FArchive> HeldWriter(IFileManager::Get().CreateFileWriter(*Held, FILEWRITE_Append));
		TestTrue(TEXT("Opened a writer on Viewport_Held.mp4.partial"), HeldWriter.IsValid());

		const TArray<FString> Deleted = UE::SceneCaptureToolset::Recording::SweepStalePartialRecordings(Directory);
		TestTrue(TEXT("Recent partial survives"), Exists(Recent));
		TestFalse(TEXT("Recent partial not reported"), Deleted.Contains(Recent));
		TestEqual(TEXT("Held partial reported only if it is gone"), Deleted.Contains(Held), !Exists(Held));
#if PLATFORM_WINDOWS
		const IConsoleVariable* AllowDeleteOpenFiles = IConsoleManager::Get().FindConsoleVariable(TEXT("file.allowdeleteopenfiles"));
		if (!AllowDeleteOpenFiles || !AllowDeleteOpenFiles->GetBool())
		{
			TestTrue(TEXT("Held partial survives: Windows refuses to delete a file opened without delete sharing"), Exists(Held));
		}
#endif
	});

	It("SweepKeepsPartialOwnedByLiveProcess", [this]()
	{
		const FString Recording = FPaths::Combine(Directory, TEXT("Viewport_Live.mp4"));
		const FString Partial = MakeFile(TEXT("Viewport_Live.mp4.partial"), 100, 0);
		TestTrue(TEXT("Wrote the owner sidecar"), UE::SceneCaptureToolset::Recording::WritePartialRecordingOwner(Recording,
			UE::SceneCaptureToolset::Recording::GetCurrentPartialRecordingOwner()));
		const TArray<FString> Deleted = UE::SceneCaptureToolset::Recording::SweepStalePartialRecordings(Directory);
		TestTrue(TEXT("The aged partial of a live owner survives"), Exists(Partial));
		TestTrue(TEXT("Its sidecar survives"), Exists(UE::SceneCaptureToolset::Recording::GetPartialRecordingOwnerPath(Recording)));
		TestEqual(TEXT("Nothing deleted"), Deleted.Num(), 0);
	});

	It("SweepDeletesPartialOfExitedOwner", [this]()
	{
		using namespace UE::SceneCaptureToolset::Recording;
		struct FCase
		{
			const TCHAR* Name;
			FPartialRecordingOwner Owner;
		};
		TArray<FCase> Cases;
		Cases.Add({ TEXT("Viewport_NoProcess.mp4"), FPartialRecordingOwner{ 0, 0 } });
#if PLATFORM_WINDOWS
		// This process's id with another start time stands in for an id the system has since reused.
		FPartialRecordingOwner Reused = GetCurrentPartialRecordingOwner();
		Reused.ProcessStartTime += 1;
		Cases.Add({ TEXT("Viewport_Reused.mp4"), Reused });
#endif
		TArray<FString> Expected;
		for (const FCase& Case : Cases)
		{
			const FString Recording = FPaths::Combine(Directory, Case.Name);
			Expected.Add(MakeFile(FString(Case.Name) + TEXT(".partial"), 100, 0));
			TestTrue(FString::Printf(TEXT("Wrote %s's sidecar"), Case.Name), WritePartialRecordingOwner(Recording, Case.Owner));
		}
		// A sidecar whose partial is already gone, from an owner that has exited.
		const FString Orphan = FPaths::Combine(Directory, TEXT("Viewport_Orphan.mp4"));
		TestTrue(TEXT("Wrote the orphaned sidecar"), WritePartialRecordingOwner(Orphan, FPartialRecordingOwner{ 0, 0 }));

		TArray<FString> Deleted = SweepStalePartialRecordings(Directory);
		Deleted.Sort();
		Expected.Sort();
		TestTrue(FString::Printf(TEXT("Deleted exactly the exited owners' partials: %s"), *FString::Join(Deleted, TEXT(", "))), Deleted == Expected);
		for (const FCase& Case : Cases)
		{
			TestFalse(FString::Printf(TEXT("%s's sidecar is deleted with it"), Case.Name), Exists(GetPartialRecordingOwnerPath(FPaths::Combine(Directory, Case.Name))));
		}
		TestFalse(TEXT("The orphaned sidecar is deleted"), Exists(GetPartialRecordingOwnerPath(Orphan)));
	});

	It("SweepIgnoresMissingDirectory", [this]()
	{
		const FString Missing = FPaths::Combine(Directory, TEXT("Missing"));
		TestEqual(TEXT("Nothing deleted"), UE::SceneCaptureToolset::Recording::SweepStalePartialRecordings(Missing).Num(), 0);
		TestFalse(TEXT("Directory not created"), IFileManager::Get().DirectoryExists(*Missing));
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
