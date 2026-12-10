// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AnyOf.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Encoder/ITmvMediaMuxerFactory.h"
#include "Encoder/TmvMediaEncoderOptions.h"
#include "Engine/TextureDefines.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "ITmvMediaModule.h"
#include "Misc/FileHelper.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "TmvMediaTranscodeEditorSubsystem.h"
#include "Transcoder/TmvMediaTranscodeList.h"
#include "Transcoder/TmvMediaTranscodeSerialization.h"
#include "UObject/Package.h"

namespace UE::TmvMediaEditor::Tests
{
	/** Runs Call in a script frame, as a Python or MCP call does, and returns the errors it raised. */
	static FString CaptureRaisedErrors(TFunction<void()>&& Call)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	/** Submits a job that should be refused, and returns the errors raised. Cancels the job if it was queued anyway. */
	static FString SubmitExpectingRaise(UTmvMediaTranscodeEditorSubsystem& InSubsystem, const FTmvMediaTranscodeListItem& InJob)
	{
		UTmvMediaTranscodeJobResult* Result = nullptr;
		const FString RaisedErrors = CaptureRaisedErrors([&InSubsystem, &InJob, &Result]() { Result = InSubsystem.SubmitTranscodeJob(InJob); });
		if (Result && !Result->bIsComplete)
		{
			CaptureRaisedErrors([&InSubsystem, Result]() { InSubsystem.CancelTranscodeJob(Result->JobId); });
		}
		return RaisedErrors;
	}

	static UTmvMediaTranscodeEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UTmvMediaTranscodeEditorSubsystem>() : nullptr;
	}

	/** Not every platform registers a muxer; container output needs one. */
	static bool HasMuxerFactory()
	{
		TArray<TWeakPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>> MuxerFactories;
		if (const ITmvMediaModule* TmvMediaModule = ITmvMediaModule::Get())
		{
			TmvMediaModule->GetMuxerFactories(MuxerFactories);
		}
		return Algo::AnyOf(MuxerFactories, [](const TWeakPtr<ITmvMediaMuxerFactory, ESPMode::ThreadSafe>& InFactory) { return InFactory.IsValid(); });
	}

	/** A job that passes validation, reading a file that does not exist. */
	static FTmvMediaTranscodeListItem MakeJobWithMissingInput(const UTmvMediaTranscodeEditorSubsystem& InSubsystem)
	{
		FTmvMediaTranscodeListItem Job = InSubsystem.MakeTranscodeJob();
		Job.Name = TEXT("TmvMediaTranscodeEditorSubsystemTest");
		Job.Settings.InputPath.FilePath = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("NoSuchInput"), TEXT("Missing.0001.exr"));
		Job.Settings.OutputPath.Path = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaTranscodeEditorSubsystemSubmitTest"));
		if (!HasMuxerFactory())
		{
			Job.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
		}
		return Job;
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaTranscodeEditorSubsystemSubmitTest, "System.Plugins.TmvMedia.TranscodeEditorSubsystem.Submit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FTmvMediaTranscodeEditorSubsystemSubmitTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Tests;

	UTmvMediaTranscodeEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The TMV transcode editor subsystem is not available."));
		return false;
	}

	const bool bHasMuxer = HasMuxerFactory();
	const FTmvMediaTranscodeListItem DefaultJob = Subsystem->MakeTranscodeJob();
	TestFalse(TEXT("A new job has a name"), DefaultJob.Name.IsEmpty());
	TestTrue(TEXT("A new job has encoder options"), DefaultJob.EncoderOptions.IsValid());
	TestEqual(TEXT("A new job has a muxer when one is registered"), !DefaultJob.Settings.Muxer.Name.IsNone(), bHasMuxer);
	TestNotEqual(TEXT("New jobs have unique names"), DefaultJob.Name, Subsystem->MakeTranscodeJob().Name);

	// Raise paths. A raise is also logged, so each is declared to keep the run free of unexpected errors.
	AddExpectedErrorPlain(TEXT("has no Name"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not valid:"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("has no EncoderOptions"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("names no Muxer"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("the folder is not writable"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not a valid asset name"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("cannot make its output asset '"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("the asset path is longer than"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("its encoder does not support the destination color space"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("names an unknown Muxer"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("that is not a valid file name"), EAutomationExpectedErrorFlags::Contains, bHasMuxer ? 2 : 1);

	const FTmvMediaTranscodeListItem ValidJob = MakeJobWithMissingInput(*Subsystem);
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*ValidJob.Settings.OutputPath.Path, /*RequireExists*/ false, /*Tree*/ true);
	};

	FTmvMediaTranscodeListItem Job = ValidJob;
	Job.Name.Reset();
	FString RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("A job without a name raises"), RaisedErrors.Contains(TEXT("has no Name")));

	Job = ValidJob;
	Job.Settings.OutputPath.Path.Reset();
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("A job without an output path raises"), RaisedErrors.Contains(TEXT("is not valid:")));

	Job = ValidJob;
	Job.EncoderOptions.Reset();
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("A job without encoder options raises"), RaisedErrors.Contains(TEXT("has no EncoderOptions")));

	Job = ValidJob;
	Job.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
	Job.Settings.Muxer.Name = NAME_None;
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("A container job without a muxer raises"), RaisedErrors.Contains(TEXT("names no Muxer")));

	Job = ValidJob;
	Job.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::Container;
	Job.Settings.Muxer.Name = TEXT("TmvMediaTranscodeEditorSubsystemTestNoSuchMuxer");
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("A container job with an unknown muxer raises"), RaisedErrors.Contains(TEXT("names an unknown Muxer")));

	// Only container output is named after the job's Name.
	if (bHasMuxer)
	{
		Job = ValidJob;
		Job.Name = TEXT("../OutsideTheOutputFolder");
		RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
		TestTrue(TEXT("A job name with path separators raises when it names the output file"), RaisedErrors.Contains(TEXT("that is not a valid file name")));
	}

	// Jobs accepted here read a missing input, so they fail to start.
	AddExpectedErrorPlain(TEXT("Failed to validate"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("Failed to create a media source"), EAutomationExpectedErrorFlags::Contains, -1);
	AddExpectedErrorPlain(TEXT("failed to start"), EAutomationExpectedErrorFlags::Contains, -1);

	// Image sequence output does not use the job's Name as a file name, so it is not checked as one.
	Job = ValidJob;
	Job.Name = TEXT("Image/Sequence");
	Job.Settings.OutputFormat = ETmvMediaTranscodeOutputFormat::FileSequence;
	UTmvMediaTranscodeJobResult* ImageSequenceResult = nullptr;
	RaisedErrors = CaptureRaisedErrors([Subsystem, &Job, &ImageSequenceResult]() { ImageSequenceResult = Subsystem->SubmitTranscodeJob(Job); });
	TestTrue(TEXT("An image sequence job whose name is not a valid file name is accepted"), RaisedErrors.IsEmpty() && ImageSequenceResult != nullptr);
	if (ImageSequenceResult && !ImageSequenceResult->bIsComplete)
	{
		CaptureRaisedErrors([Subsystem, ImageSequenceResult]() { Subsystem->CancelTranscodeJob(ImageSequenceResult->JobId); });
	}

	Job = ValidJob;
	Job.Settings.OutputBaseName = TEXT("..");
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("An output base name of dots raises"), RaisedErrors.Contains(TEXT("that is not a valid file name")));

	const FName PermissionOwner(TEXT("TmvMediaTranscodeEditorSubsystemTest"));
	const FString DeniedFolder(TEXT("/Game/TmvMediaTranscodeEditorSubsystemTestDenied"));
	IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(PermissionOwner, DeniedFolder);
	Job = ValidJob;
	Job.Settings.bMakeOutputAsset = true;
	Job.Settings.OutputAssetDirectory.Path = DeniedFolder;
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(PermissionOwner);
	TestTrue(TEXT("An output asset in a folder that is not writable raises"), RaisedErrors.Contains(TEXT("the folder is not writable")));

	Job = ValidJob;
	Job.Name = TEXT("Not An Asset Name");
	Job.Settings.bMakeOutputAsset = true;
	Job.Settings.OutputAssetDirectory.Path = TEXT("/Game/TmvMediaTranscodeEditorSubsystemTest");
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("An output asset name that is not a valid asset name raises"), RaisedErrors.Contains(TEXT("is not a valid asset name")));

	Job = ValidJob;
	Job.Settings.bMakeOutputAsset = true;
	Job.Settings.OutputAssetDirectory.Path = TEXT("/TmvMediaTranscodeEditorSubsystemTestUnmountedRoot");
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("An output asset outside the mounted content roots raises"), RaisedErrors.Contains(TEXT("cannot make its output asset '")));

	Job = ValidJob;
	Job.Name = FString::ChrN(NAME_SIZE, TEXT('a'));
	Job.Settings.bMakeOutputAsset = true;
	Job.Settings.OutputAssetDirectory.Path = TEXT("/Game");
	RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
	TestTrue(TEXT("An output asset path that is too long raises"), RaisedErrors.Contains(TEXT("the asset path is longer than")));

	// A color space the default encoder does not support, if it restricts them.
	Job = ValidJob;
	FTmvMediaEncoderOptions& EncoderOptions = Job.EncoderOptions.GetMutable();
	TArray<ETextureColorSpace> SupportedColorSpaces;
	EncoderOptions.GetSupportedDestinationColorSpaces(SupportedColorSpaces);
	for (uint8 Value = 0; Value < static_cast<uint8>(ETextureColorSpace::TCS_MAX); ++Value)
	{
		if (!SupportedColorSpaces.IsEmpty() && !SupportedColorSpaces.Contains(static_cast<ETextureColorSpace>(Value)))
		{
			EncoderOptions.bEnableColorManagement = true;
			EncoderOptions.DestinationColorSpace = static_cast<ETextureColorSpace>(Value);
			RaisedErrors = SubmitExpectingRaise(*Subsystem, Job);
			TestTrue(TEXT("A destination color space the encoder does not support raises"), RaisedErrors.Contains(TEXT("its encoder does not support the destination color space")));
			break;
		}
	}

	// A job only fails to start inside SubmitTranscodeJob when no other job is queued or running.
	if (!Subsystem->ListTranscodeJobs().IsEmpty())
	{
		AddInfo(TEXT("Other transcode jobs are queued; the start failure is not checked."));
		return true;
	}

	// A valid job whose input cannot be read is queued, then fails to start; the result carries the job's error.
	UTmvMediaTranscodeJobResult* Result = nullptr;
	RaisedErrors = CaptureRaisedErrors([Subsystem, &ValidJob, &Result]() { Result = Subsystem->SubmitTranscodeJob(ValidJob); });
	TestTrue(TEXT("A valid job raises nothing"), RaisedErrors.IsEmpty());
	if (!Result)
	{
		AddError(TEXT("A valid job returns a result."));
		return false;
	}
	TestTrue(TEXT("The result names the job"), Result->JobId.IsValid());
	TestTrue(TEXT("A job that cannot start completes its result"), Result->bIsComplete);
	TestTrue(TEXT("A job that cannot start completes with the job's own error"), Result->Error.Contains(TEXT("Failed to create a media source")));
	if (!Result->bIsComplete)
	{
		CaptureRaisedErrors([Subsystem, Result]() { Subsystem->CancelTranscodeJob(Result->JobId); });
	}

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaTranscodeEditorSubsystemJobsTest, "System.Plugins.TmvMedia.TranscodeEditorSubsystem.Jobs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FTmvMediaTranscodeEditorSubsystemJobsTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Tests;

	UTmvMediaTranscodeEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The TMV transcode editor subsystem is not available."));
		return false;
	}

	AddExpectedErrorPlain(TEXT("is queued or running"), EAutomationExpectedErrorFlags::Contains, 2);

	const FGuid UnknownId = FGuid::NewGuid();
	FString RaisedErrors = CaptureRaisedErrors([Subsystem, &UnknownId]() { Subsystem->GetTranscodeJob(UnknownId); });
	TestTrue(TEXT("Getting an unknown job raises"), RaisedErrors.Contains(TEXT("is queued or running")));

	RaisedErrors = CaptureRaisedErrors([Subsystem, &UnknownId]() { Subsystem->CancelTranscodeJob(UnknownId); });
	TestTrue(TEXT("Cancelling an unknown job raises"), RaisedErrors.Contains(TEXT("is queued or running")));

	TestFalse(TEXT("An unknown job is not listed"), Subsystem->ListTranscodeJobs().ContainsByPredicate(
		[&UnknownId](const FTmvMediaTranscodeJobInfo& InJob) { return InJob.Id == UnknownId; }));

	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaTranscodeEditorSubsystemLoadTest, "System.Plugins.TmvMedia.TranscodeEditorSubsystem.Load", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FTmvMediaTranscodeEditorSubsystemLoadTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Tests;

	UTmvMediaTranscodeEditorSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The TMV transcode editor subsystem is not available."));
		return false;
	}

	const FString Folder = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("TmvMediaTranscodeEditorSubsystemTest"));
	const FString ListPath = FPaths::Combine(Folder, TEXT("JobList.json"));
	const FString JobPath = FPaths::Combine(Folder, TEXT("ExportedJob.json"));
	const FString NotAListPath = FPaths::Combine(Folder, TEXT("NotAList.json"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*Folder, /*RequireExists*/ false, /*Tree*/ true);
	};

	// A list as the TMV Transcoder panel saves it
	UTmvMediaTranscodeList* List = NewObject<UTmvMediaTranscodeList>(GetTransientPackage());
	List->InsertItemAt(0);
	List->GetItemMutable(0)->Name = TEXT("SavedJob");
	{
		const TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*ListPath));
		if (!Writer || !UE::TmvMedia::TranscodeSerialization::SerializeTranscodeListToJson(*Writer, *List))
		{
			AddError(FString::Printf(TEXT("Could not write '%s'."), *ListPath));
			return false;
		}
	}

	TArray<FTmvMediaTranscodeListItem> Jobs;
	FString RaisedErrors = CaptureRaisedErrors([Subsystem, &ListPath, &Jobs]() { Jobs = Subsystem->LoadTranscodeJobList(ListPath); });
	TestTrue(TEXT("Loading a job list raises nothing"), RaisedErrors.IsEmpty());
	if (TestEqual(TEXT("Every job of the list is loaded"), Jobs.Num(), 1))
	{
		TestEqual(TEXT("The job keeps its name"), Jobs[0].Name, FString(TEXT("SavedJob")));
		TestTrue(TEXT("The job keeps its encoder options"), Jobs[0].EncoderOptions.IsValid());
	}

	// A single job as the TMV Transcoder panel exports it
	FTmvMediaTranscodeListItem ExportedJob = Subsystem->MakeTranscodeJob();
	ExportedJob.Settings.OutputBaseName = TEXT("ExportedOutput");
	{
		const TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*JobPath));
		if (!Writer || !UE::TmvMedia::TranscodeSerialization::SerializeTranscodeJobSettingsToJson(*Writer, &ExportedJob.Settings, ExportedJob.EncoderOptions))
		{
			AddError(FString::Printf(TEXT("Could not write '%s'."), *JobPath));
			return false;
		}
	}

	FTmvMediaTranscodeListItem Job;
	RaisedErrors = CaptureRaisedErrors([Subsystem, &JobPath, &Job]() { Job = Subsystem->LoadTranscodeJob(JobPath); });
	TestTrue(TEXT("Loading a job raises nothing"), RaisedErrors.IsEmpty());
	TestEqual(TEXT("The job is named after its file"), Job.Name, FString(TEXT("ExportedJob")));
	TestEqual(TEXT("The job keeps its settings"), Job.Settings.OutputBaseName, FString(TEXT("ExportedOutput")));
	TestTrue(TEXT("The job keeps its encoder options"), Job.EncoderOptions.IsValid());

	// Raise paths
	AddExpectedErrorPlain(TEXT("Cannot open"), EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("is not a TMV transcode job list"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not a TMV transcode job ("), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("Couldn't parse json data."), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("Couldn't find \"JobSettings\" in json."), EAutomationExpectedErrorFlags::Contains, 1);

	const FString MissingPath = FPaths::Combine(Folder, TEXT("NoSuchFile.json"));
	RaisedErrors = CaptureRaisedErrors([Subsystem, &MissingPath]() { Subsystem->LoadTranscodeJobList(MissingPath); });
	TestTrue(TEXT("A missing job list file raises"), RaisedErrors.Contains(TEXT("Cannot open")));
	RaisedErrors = CaptureRaisedErrors([Subsystem, &MissingPath]() { Subsystem->LoadTranscodeJob(MissingPath); });
	TestTrue(TEXT("A missing job file raises"), RaisedErrors.Contains(TEXT("Cannot open")));

	FFileHelper::SaveStringToFile(TEXT("not json"), *NotAListPath);
	RaisedErrors = CaptureRaisedErrors([Subsystem, &NotAListPath]() { Subsystem->LoadTranscodeJobList(NotAListPath); });
	TestTrue(TEXT("A file that is not a job list raises"), RaisedErrors.Contains(TEXT("is not a TMV transcode job list")));

	RaisedErrors = CaptureRaisedErrors([Subsystem, &ListPath]() { Subsystem->LoadTranscodeJob(ListPath); });
	TestTrue(TEXT("A job list loaded as a single job raises"), RaisedErrors.Contains(TEXT("is not a TMV transcode job (")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
