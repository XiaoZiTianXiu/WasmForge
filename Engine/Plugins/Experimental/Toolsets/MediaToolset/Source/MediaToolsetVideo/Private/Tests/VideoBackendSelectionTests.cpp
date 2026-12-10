// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Ffmpeg/FfmpegProcess.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProperties.h"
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
#include "Templates/UniquePtr.h"
#include "VideoBackendSelection.h"

namespace
{
	const TCHAR* const BackendSelectionCVarName = TEXT("r.MediaToolsetVideo.Backend");
	const TCHAR* const BackendSelectionFfmpegPathCVarName = TEXT("r.MediaToolsetVideo.FfmpegPath");

	void SetBackendSelectionCVar(const TCHAR* Name, const FString& Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variable->Set(*Value, ECVF_SetByCode);
		}
	}

	FString GetBackendSelectionCVar(const TCHAR* Name)
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
		return Variable ? Variable->GetString() : FString();
	}
}

BEGIN_DEFINE_SPEC(FVideoBackendSelectionSpec, "AIAssistant.Toolsets.MediaToolset.VideoBackend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	FString SavedBackend;
	FString SavedFfmpegPath;
	FString Directory;

	/** An ffmpeg path that does not exist, so the ffmpeg backends report themselves unavailable. */
	FString GetMissingFfmpegPath() const
	{
		return FPaths::Combine(Directory, TEXT("NoSuchFfmpeg"), TEXT("ffmpeg.exe"));
	}

	/** Whether a writer from Create opens and finalizes a short clip at VideoPath. */
	bool WriteClipWithSelectedBackend(const FString& VideoPath, FString& OutError);
END_DEFINE_SPEC(FVideoBackendSelectionSpec)

// Defined out of the class body: MSVC flags TIntPoint's defaulted copy as deprecated when it is first used inside
// a spec class.
bool FVideoBackendSelectionSpec::WriteClipWithSelectedBackend(const FString& VideoPath, FString& OutError)
{
	const TUniquePtr<UE::MediaToolsetVideo::IVideoFileWriter> Writer = UE::MediaToolsetVideo::IVideoFileWriter::Create();
	if (!Writer)
	{
		OutError = TEXT("Create returned no writer.");
		return false;
	}
	const FIntPoint Size(64, 64);
	if (!Writer->Open(VideoPath, Size, 10.0, OutError))
	{
		return false;
	}
	TArray<FColor> Pixels;
	Pixels.Init(FColor(255, 0, 0), Size.X * Size.Y);
	return Writer->WriteFrame(Pixels, 0.0, OutError) && Writer->WriteFrame(Pixels, 0.1, OutError) && Writer->Finalize(OutError);
}

void FVideoBackendSelectionSpec::Define()
{
	using namespace UE::MediaToolsetVideo;

	BeforeEach([this]()
	{
		SavedBackend = GetBackendSelectionCVar(BackendSelectionCVarName);
		SavedFfmpegPath = GetBackendSelectionCVar(BackendSelectionFfmpegPathCVarName);
		Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), TEXT("VideoBackendSelectionTests"),
			FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		IFileManager::Get().MakeDirectory(*Directory, true);
	});

	AfterEach([this]()
	{
		SetBackendSelectionCVar(BackendSelectionCVarName, SavedBackend);
		SetBackendSelectionCVar(BackendSelectionFfmpegPathCVarName, SavedFfmpegPath);
		IFileManager::Get().DeleteDirectory(*Directory, false, true);
	});

	It("ParsesEveryAcceptedValue", [this]()
	{
		const EVideoBackend BuildDefault = MEDIATOOLSET_WITH_MEDIA_FOUNDATION ? EVideoBackend::MediaFoundation : EVideoBackend::Ffmpeg;
		struct FCase
		{
			const TCHAR* Value;
			EVideoBackend Expected;
		};
		const FCase Cases[] = {
			{ TEXT("auto"), BuildDefault },
			{ TEXT(""), BuildDefault },
			{ TEXT(" Auto "), BuildDefault },
			{ TEXT("mediafoundation"), EVideoBackend::MediaFoundation },
			{ TEXT("MediaFoundation"), EVideoBackend::MediaFoundation },
			{ TEXT("ffmpeg"), EVideoBackend::Ffmpeg },
			{ TEXT("FFMPEG"), EVideoBackend::Ffmpeg },
		};
		for (const FCase& Case : Cases)
		{
			SetBackendSelectionCVar(BackendSelectionCVarName, Case.Value);
			EVideoBackend Backend = EVideoBackend::MediaFoundation;
			FString Error;
			const bool bParsed = GetSelectedVideoBackend(Backend, Error);
			TestTrue(FString::Printf(TEXT("'%s' parses (error: '%s')"), Case.Value, *Error), bParsed);
			TestTrue(FString::Printf(TEXT("'%s' selects %s, got %s"), Case.Value, LexToString(Case.Expected), LexToString(Backend)), bParsed && Backend == Case.Expected);
		}
	});

	It("UnknownValueIsUnsupportedNamingIt", [this]()
	{
		SetBackendSelectionCVar(BackendSelectionCVarName, TEXT("quicktime"));
		FString Error;
		TestFalse(TEXT("The writer is unsupported"), IVideoFileWriter::IsSupported(Error));
		TestTrue(FString::Printf(TEXT("Error '%s' names the value and the accepted ones"), *Error),
			Error.Contains(TEXT("quicktime")) && Error.Contains(TEXT("auto, mediafoundation or ffmpeg")));
		FString RecordingError;
		TestFalse(TEXT("A recording is unsupported"), FVideoRecording::IsSupported(RecordingError));
		TestEqual(TEXT("A recording reports the writer's error"), RecordingError, Error);
		TestFalse(TEXT("Create makes no writer"), IVideoFileWriter::Create().IsValid());
		TestFalse(TEXT("Create makes no reader"), IVideoFrameReader::Create().IsValid());
		FVideoWriterSelection Selection;
		FString SelectionError;
		TestFalse(TEXT("A recording selects no writer"), SelectVideoWriter(Selection, SelectionError));
		TestTrue(FString::Printf(TEXT("And says why: '%s'"), *SelectionError), SelectionError.Contains(TEXT("quicktime")));

		FMediaRequestTracker Tracker(TEXT("VideoBackendSelectionTests"));
		Tracker.Initialize();
		FVideoRecordingSettings Settings;
		Settings.FilesystemPath = FPaths::Combine(Directory, TEXT("quicktime.mp4"));
		Settings.Dimensions = FIntPoint(64, 64);
		const TSharedRef<FVideoRecording, ESPMode::ThreadSafe> Recording = FVideoRecording::Start(Tracker, Settings);
		const bool bSettled = Recording->TryJoin();
		TestTrue(TEXT("Start settles at once, starting no worker"), bSettled);
		if (!bSettled)
		{
			// The cvar did not take, so a real worker started; it must end before the tracker shuts down.
			Recording->Discard();
			Recording->Join();
		}
		const FVideoRecordingProgress Progress = Recording->GetProgress();
		TestTrue(FString::Printf(TEXT("It failed naming the value: '%s'"), *Progress.Error),
			Progress.State == EVideoRecordingState::Failed && Progress.Error.Contains(TEXT("quicktime")));
		Tracker.Shutdown();
	});

	It("FfmpegSelectsTheFfmpegBackends", [this]()
	{
		FString UnavailableReason;
		if (!IsFfmpegWriterAvailable(UnavailableReason))
		{
			AddInfo(FString::Printf(TEXT("Skipped: the ffmpeg writer is unavailable. %s"), *UnavailableReason));
			return;
		}
		SetBackendSelectionCVar(BackendSelectionCVarName, TEXT("ffmpeg"));
		FString Error;
		TestTrue(FString::Printf(TEXT("Supported with ffmpeg on PATH (error: '%s')"), *Error), IVideoFileWriter::IsSupported(Error));
		FVideoWriterSelection Selection;
		FString SelectionError;
		TestTrue(TEXT("A recording selects a writer"), SelectVideoWriter(Selection, SelectionError));
		TestTrue(TEXT("The ffmpeg one"), Selection.Backend == EVideoBackend::Ffmpeg);
		TestTrue(FString::Printf(TEXT("With ffmpeg already resolved to an existing file: '%s'"), *Selection.FfmpegExecutablePath),
			!Selection.FfmpegExecutablePath.IsEmpty() && IFileManager::Get().FileExists(*Selection.FfmpegExecutablePath));
		const FString VideoPath = FPaths::Combine(Directory, TEXT("ffmpeg.mp4"));
		FString WriteError;
		TestTrue(FString::Printf(TEXT("Create's writer records a clip (error: '%s')"), *WriteError), WriteClipWithSelectedBackend(VideoPath, WriteError));

		// With ffmpeg missing, only the ffmpeg backends fail, so these failures show which backend Create chose.
		const FString MissingPath = GetMissingFfmpegPath();
		SetBackendSelectionCVar(BackendSelectionFfmpegPathCVarName, MissingPath);
		Error.Reset();
		TestFalse(TEXT("Unsupported once ffmpeg is missing"), IVideoFileWriter::IsSupported(Error));
		TestTrue(FString::Printf(TEXT("Error '%s' names the backend, the setting and the missing path"), *Error),
			Error.Contains(TEXT("ffmpeg video backend")) && Error.Contains(TEXT("r.MediaToolsetVideo.Backend")) && Error.Contains(MissingPath));
		FString RecordingError;
		TestFalse(TEXT("A recording is unsupported too"), FVideoRecording::IsSupported(RecordingError));

		const TUniquePtr<IVideoFileWriter> Writer = IVideoFileWriter::Create();
		FString OpenError;
		TestTrue(TEXT("Create still makes a writer"), Writer.IsValid());
		TestFalse(TEXT("It cannot open"), Writer && Writer->Open(FPaths::Combine(Directory, TEXT("missing.mp4")), FIntPoint(64, 64), 10.0, OpenError));
		TestTrue(FString::Printf(TEXT("Because ffmpeg is missing: '%s'"), *OpenError), OpenError.Contains(TEXT("ffmpeg was not found")));

		const TUniquePtr<IVideoFrameReader> Reader = IVideoFrameReader::Create();
		OpenError.Reset();
		TestTrue(TEXT("Create makes a reader"), Reader.IsValid());
		TestFalse(TEXT("It cannot open a valid file"), Reader && Reader->Open(VideoPath, OpenError));
		TestTrue(FString::Printf(TEXT("Because ffmpeg is missing: '%s'"), *OpenError), OpenError.Contains(TEXT("ffmpeg was not found")));
	});

	It("MediaFoundationSelectsTheMediaFoundationBackends", [this]()
	{
		for (const TCHAR* Value : { TEXT("mediafoundation"), TEXT("auto") })
		{
			SetBackendSelectionCVar(BackendSelectionCVarName, Value);
			SetBackendSelectionCVar(BackendSelectionFfmpegPathCVarName, GetMissingFfmpegPath());
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
			FString InstalledError;
			if (!IsMediaFoundationInstalled(InstalledError))
			{
				AddInfo(FString::Printf(TEXT("Skipped: Media Foundation is not installed. %s"), *InstalledError));
				return;
			}
			FString Error;
			TestTrue(FString::Printf(TEXT("'%s': supported without ffmpeg (error: '%s')"), Value, *Error), IVideoFileWriter::IsSupported(Error));
			// Neither ffmpeg backend could work with ffmpeg missing, so success shows Create chose Media Foundation.
			const FString VideoPath = FPaths::Combine(Directory, FString::Printf(TEXT("%s.mp4"), Value));
			FString WriteError;
			TestTrue(FString::Printf(TEXT("'%s': Create's writer records a clip without ffmpeg (error: '%s')"), Value, *WriteError), WriteClipWithSelectedBackend(VideoPath, WriteError));
			const TUniquePtr<IVideoFrameReader> Reader = IVideoFrameReader::Create();
			FString OpenError;
			TestTrue(FString::Printf(TEXT("'%s': Create's reader opens it without ffmpeg (error: '%s')"), Value, *OpenError), Reader && Reader->Open(VideoPath, OpenError));
#else
			if (FCString::Stricmp(Value, TEXT("auto")) == 0)
			{
				continue;
			}
			FString Error;
			TestFalse(TEXT("Unsupported where Media Foundation is not built"), IVideoFileWriter::IsSupported(Error));
			TestTrue(FString::Printf(TEXT("Error '%s' names the backend and the platform"), *Error),
				Error.Contains(TEXT("mediafoundation")) && Error.Contains(FString(FPlatformProperties::IniPlatformName())));
			TestFalse(TEXT("Create makes no writer"), IVideoFileWriter::Create().IsValid());
			TestFalse(TEXT("Create makes no reader"), IVideoFrameReader::Create().IsValid());
#endif
		}
	});

#if PLATFORM_DESKTOP
	It("MeasuresTheSupportCheck", [this]()
	{
		FString UnavailableReason;
		if (!IsFfmpegWriterAvailable(UnavailableReason))
		{
			AddInfo(FString::Printf(TEXT("Skipped: the ffmpeg writer is unavailable. %s"), *UnavailableReason));
			return;
		}
		SetBackendSelectionCVar(BackendSelectionCVarName, TEXT("ffmpeg"));
		FString FfmpegPath;
		FString Error;
		double StartSeconds = FPlatformTime::Seconds();
		const bool bResolved = Ffmpeg::ResolveFfmpegExecutable(FfmpegPath, Error);
		const double ResolveSeconds = FPlatformTime::Seconds() - StartSeconds;
		if (!TestTrue(TEXT("ffmpeg resolves"), bResolved))
		{
			AddError(Error);
			return;
		}

		// The encoder listing that the first check of a path runs, timed directly since its result is cached.
		const FString Arguments[] = { TEXT("-hide_banner"), TEXT("-encoders") };
		TArray<uint8> StdOut;
		FString StdErr;
		int32 ReturnCode = 0;
		StartSeconds = FPlatformTime::Seconds();
		TestTrue(TEXT("The encoder listing runs"), Ffmpeg::RunProcess(FfmpegPath, Arguments, 30.0, StdOut, StdErr, ReturnCode, Error) && ReturnCode == 0);
		const double ProbeSeconds = FPlatformTime::Seconds() - StartSeconds;

		// Once untimed, so the loop below measures only remembered results whatever ran before this test.
		TestTrue(TEXT("Supported"), IVideoFileWriter::IsSupported(Error));
		constexpr int32 CachedChecks = 20;
		StartSeconds = FPlatformTime::Seconds();
		for (int32 Index = 0; Index < CachedChecks; ++Index)
		{
			TestTrue(TEXT("Supported"), IVideoFileWriter::IsSupported(Error));
		}
		const double CachedSeconds = (FPlatformTime::Seconds() - StartSeconds) / CachedChecks;
		AddInfo(FString::Printf(TEXT("IsSupported with ffmpeg: resolving the executable %.2f ms; the uncached encoder probe %.1f ms; a cached check %.2f ms."),
			ResolveSeconds * 1000.0, ProbeSeconds * 1000.0, CachedSeconds * 1000.0));
	});
#endif

#if PLATFORM_WINDOWS
	It("RemembersAFailedProbeUntilTheExecutableChanges", [this]()
	{
		// A real program that exits non-zero when asked for -encoders, standing in for a broken ffmpeg.
		const FString FakeFfmpegPath = FPaths::Combine(Directory, TEXT("FakeFfmpeg"), TEXT("ffmpeg.exe"));
		const FString SystemDirectory = FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot"));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(FakeFfmpegPath), true);
		if (!TestEqual(TEXT("where.exe copies"), IFileManager::Get().Copy(*FakeFfmpegPath, *FPaths::Combine(SystemDirectory, TEXT("System32"), TEXT("where.exe"))), static_cast<uint32>(COPY_OK)))
		{
			return;
		}
		SetBackendSelectionCVar(BackendSelectionCVarName, TEXT("ffmpeg"));
		SetBackendSelectionCVar(BackendSelectionFfmpegPathCVarName, FakeFfmpegPath);

		const int32 ProbesBefore = Ffmpeg::GetProbeCountForTesting();
		FString FirstError;
		TestFalse(TEXT("The broken ffmpeg is unsupported"), IVideoFileWriter::IsSupported(FirstError));
		TestTrue(FString::Printf(TEXT("Error '%s' says it could not list its encoders"), *FirstError), FirstError.Contains(TEXT("could not list its encoders")));
		TestEqual(TEXT("The first check probed it once"), Ffmpeg::GetProbeCountForTesting(), ProbesBefore + 1);

		FString SecondError;
		const double StartSeconds = FPlatformTime::Seconds();
		TestFalse(TEXT("Still unsupported"), IVideoFileWriter::IsSupported(SecondError));
		const double SecondSeconds = FPlatformTime::Seconds() - StartSeconds;
		TestEqual(TEXT("The second check did not probe it again"), Ffmpeg::GetProbeCountForTesting(), ProbesBefore + 1);
		TestEqual(TEXT("And gave the same reason"), SecondError, FirstError);
		AddInfo(FString::Printf(TEXT("The remembered failed check took %.2f ms."), SecondSeconds * 1000.0));

		// A replaced or repaired executable has a new modification time, which must bring a fresh probe.
		const FFileStatData Stat = IFileManager::Get().GetStatData(*FakeFfmpegPath);
		TestTrue(TEXT("The time stamp moves"), IFileManager::Get().SetTimeStamp(*FakeFfmpegPath, Stat.ModificationTime + FTimespan::FromSeconds(10.0)));
		FString ThirdError;
		TestFalse(TEXT("Unsupported after the change too"), IVideoFileWriter::IsSupported(ThirdError));
		TestEqual(TEXT("The changed file was probed again"), Ffmpeg::GetProbeCountForTesting(), ProbesBefore + 2);
	});
#endif
}

#endif // WITH_DEV_AUTOMATION_TESTS
