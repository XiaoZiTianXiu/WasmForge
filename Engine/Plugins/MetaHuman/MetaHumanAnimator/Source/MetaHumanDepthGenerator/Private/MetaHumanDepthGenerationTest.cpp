// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDepthGenerator.h"
#include "MetaHumanDepthGenerationUtils.h"
#include "MetaHumanDepthGeneratorAsyncResult.h"
#include "MetaHumanDepthGeneratorTypes.h"

#include "CameraCalibration.h"
#include "CaptureData.h"
#include "Features/IModularFeatures.h"
#include "IAssetTools.h"
#include "ImgMediaSource.h"
#include "MetaHumanFaceTrackerInterface.h"

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Package.h"

#include <limits>

#if WITH_AUTOMATION_TESTS

namespace UE::MetaHuman::DepthGeneration::Tests
{

/**
 * Unit tests for UMetaHumanDepthGenerator::GenerateFootageDepth: validation, calibration fallback, default paths,
 * error classification and the reflected API contract. Every rejection settles the result on the calling (game)
 * thread, so no footage or worker is needed.
 *
 * NOT covered (needs stereo footage and the depth processing plugin): a successful run, saving, and canceling a
 * running worker.
 */

static constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

static bool ErrorHasLabel(const FString& InError, const TCHAR* InLabel)
{
	return InError.StartsWith(FString::Printf(TEXT("[%s]"), InLabel));
}

static bool IsDepthProcessingAvailable()
{
	return IModularFeatures::Get().IsModularFeatureAvailable(IFaceTrackerNodeImplFactory::GetModularFeatureName());
}

static UCameraCalibration* MakeCalibration(int32 InCameraCount, UObject* InOuter = GetTransientPackage())
{
	UCameraCalibration* Calibration = NewObject<UCameraCalibration>(InOuter);
	Calibration->CameraCalibrations.SetNum(InCameraCount);
	return Calibration;
}

/** A capture with two (empty) image sequences: enough for every check before the pipeline. */
static UFootageCaptureData* MakeStereoCapture(UObject* InOuter = GetTransientPackage(), FName InName = NAME_None)
{
	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>(InOuter, InName);
	Capture->ImageSequences.Add(NewObject<UImgMediaSource>(Capture));
	Capture->ImageSequences.Add(NewObject<UImgMediaSource>(Capture));
	return Capture;
}

/** A stereo capture with a stereo calibration, in an unsaved /Temp package so default asset folders can be derived. */
/**
 * A stereo capture named InName with a stereo calibration, in a fresh unsaved package under /Temp/DepthGenerationTest
 * so a default asset folder can be derived. The package is discarded when the returned guard goes out of scope.
 */
struct FCaptureInContentFolder
{
	UFootageCaptureData* Capture = nullptr;
	UPackage* Package = nullptr;

	explicit FCaptureInContentFolder(const TCHAR* InName)
	{
		Package = CreatePackage(*FString::Printf(TEXT("/Temp/DepthGenerationTest/%s_%s"), InName, *FGuid::NewGuid().ToString()));
		Capture = MakeStereoCapture(Package, InName);
		Capture->CameraCalibrations.Add(MakeCalibration(2, Package));
	}

	~FCaptureInContentFolder()
	{
		Package->ClearFlags(RF_Standalone);
		Package->MarkAsGarbage();
	}
};

static FString TestFrameDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("DepthGeneration"));
}

static UMetaHumanGenerateDepthAsyncResult* Generate(UFootageCaptureData* InCapture, UCameraCalibration* InCalibration = nullptr,
	bool bInReplace = false, const FMetaHumanDepthGenerationOptions& InOptions = FMetaHumanDepthGenerationOptions())
{
	return UMetaHumanDepthGenerator::GenerateFootageDepth(InCapture, InCalibration, bInReplace, InOptions);
}

// ============================================================
// Rejections through the entry point
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_NullCapture,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.NullCapture", TestFlags)

bool FDepthGeneration_NullCapture::RunTest(const FString& Parameters)
{
	UMetaHumanGenerateDepthAsyncResult* Result = Generate(nullptr);

	if (!TestNotNull(TEXT("Result"), Result))
	{
		return false;
	}

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [InvalidCaptureData]"), ErrorHasLabel(Result->Error, ErrorLabel::InvalidCaptureData));
	TestFalse(TEXT("Not rooted"), Result->IsRooted());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_MonoCapture,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.MonoCapture", TestFlags)

bool FDepthGeneration_MonoCapture::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>();
	Capture->ImageSequences.Add(NewObject<UImgMediaSource>(Capture));

	const UMetaHumanGenerateDepthAsyncResult* Result = Generate(Capture, MakeCalibration(2));

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [NotStereoFootage]"), ErrorHasLabel(Result->Error, ErrorLabel::NotStereoFootage));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_InvalidDistanceRange,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.InvalidDistanceRange", TestFlags)

bool FDepthGeneration_InvalidDistanceRange::RunTest(const FString& Parameters)
{
	const TPair<float, float> Cases[] =
	{
		{ 0.0f, 25.0f },                                     // zero minimum (a zero-filled omitted field)
		{ 30.0f, 20.0f },                                    // max below min
		{ 20.0f, 20.0f },                                    // max equal to min
		{ 10.0f, 250.0f },                                   // above the supported maximum
		{ std::numeric_limits<float>::quiet_NaN(), 25.0f },  // not finite
	};

	for (const TPair<float, float>& Case : Cases)
	{
		FMetaHumanDepthGenerationOptions Options;
		Options.MinDistanceCm = Case.Key;
		Options.MaxDistanceCm = Case.Value;

		// Checked before the capture, so a null capture still reports the options.
		const UMetaHumanGenerateDepthAsyncResult* Result = Generate(nullptr, nullptr, false, Options);
		TestTrue(FString::Printf(TEXT("[%g, %g] is [InvalidOptions]"), Case.Key, Case.Value),
			Result->bIsComplete && ErrorHasLabel(Result->Error, ErrorLabel::InvalidOptions));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_InvalidOutputPaths,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.InvalidOutputPaths", TestFlags)

bool FDepthGeneration_InvalidOutputPaths::RunTest(const FString& Parameters)
{
	FMetaHumanDepthGenerationOptions BadName;
	BadName.DepthAssetName = TEXT("Not/A/Name");

	FMetaHumanDepthGenerationOptions FilesystemPackagePath;
	FilesystemPackagePath.DepthAssetPackagePath = TEXT("D:/Captures/Take01");

	FMetaHumanDepthGenerationOptions UnmountedPackagePath;
	UnmountedPackagePath.DepthAssetPackagePath = TEXT("/NotAMountedRoot/Footage");

	FMetaHumanDepthGenerationOptions ContentFrameDirectory;
	ContentFrameDirectory.DepthFrameOutputDirectory = TEXT("/Game/Footage/");

	FMetaHumanDepthGenerationOptions RelativeFrameDirectory;
	RelativeFrameDirectory.DepthFrameOutputDirectory = TEXT("Captures/Depth");

	FMetaHumanDepthGenerationOptions DriveRootSlash;
	DriveRootSlash.DepthFrameOutputDirectory = TEXT("D:/");

	FMetaHumanDepthGenerationOptions DriveRootBackslash;
	DriveRootBackslash.DepthFrameOutputDirectory = TEXT("D:\\");

	FMetaHumanDepthGenerationOptions DriveRelative;
	DriveRelative.DepthFrameOutputDirectory = TEXT("D:");

	const FMetaHumanDepthGenerationOptions* Cases[] = { &BadName, &FilesystemPackagePath, &UnmountedPackagePath, &ContentFrameDirectory, &RelativeFrameDirectory,
		&DriveRootSlash, &DriveRootBackslash, &DriveRelative };

	for (const FMetaHumanDepthGenerationOptions* Options : Cases)
	{
		const UMetaHumanGenerateDepthAsyncResult* Result = Generate(nullptr, nullptr, false, *Options);
		TestTrue(FString::Printf(TEXT("'%s%s%s' is [InvalidOutputPath]"), *Options->DepthAssetName, *Options->DepthAssetPackagePath, *Options->DepthFrameOutputDirectory),
			Result->bIsComplete && ErrorHasLabel(Result->Error, ErrorLabel::InvalidOutputPath));
	}

	FMetaHumanDepthGenerationOptions Valid;
	Valid.DepthAssetName = TEXT("Depth_Cap01");
	Valid.DepthAssetPackagePath = TEXT("/Game/Footage/");
	Valid.DepthFrameOutputDirectory = TestFrameDirectory();
	TestFalse(TEXT("Valid paths pass"), ValidateOutputPaths(Valid).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_CalibrationMissing,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.CalibrationMissing", TestFlags)

bool FDepthGeneration_CalibrationMissing::RunTest(const FString& Parameters)
{
	const UMetaHumanGenerateDepthAsyncResult* Result = Generate(MakeStereoCapture());

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [CalibrationMissing]"), ErrorHasLabel(Result->Error, ErrorLabel::CalibrationMissing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_CalibrationNotStereo,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.CalibrationNotStereo", TestFlags)

bool FDepthGeneration_CalibrationNotStereo::RunTest(const FString& Parameters)
{
	// Passed in, and the capture's own fallback: both are checked.
	const UMetaHumanGenerateDepthAsyncResult* Passed = Generate(MakeStereoCapture(), MakeCalibration(1));
	TestTrue(TEXT("Passed mono calibration is [CalibrationNotStereo]"), Passed->bIsComplete && ErrorHasLabel(Passed->Error, ErrorLabel::CalibrationNotStereo));

	UFootageCaptureData* Capture = MakeStereoCapture();
	Capture->CameraCalibrations.Add(MakeCalibration(1));
	const UMetaHumanGenerateDepthAsyncResult* Fallback = Generate(Capture);
	TestTrue(TEXT("Capture's mono calibration is [CalibrationNotStereo]"), Fallback->bIsComplete && ErrorHasLabel(Fallback->Error, ErrorLabel::CalibrationNotStereo));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_CalibrationFallback,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.CalibrationFallback", TestFlags)

bool FDepthGeneration_CalibrationFallback::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = MakeStereoCapture();
	UCameraCalibration* Own = MakeCalibration(2);
	Capture->CameraCalibrations.Add(Own);

	TValueOrError<UCameraCalibration*, FString> Fallback = ResolveCalibration(Capture, nullptr);
	TestTrue(TEXT("Null falls back to the capture's calibration"), Fallback.HasValue() && Fallback.GetValue() == Own);

	UCameraCalibration* Passed = MakeCalibration(3);
	TValueOrError<UCameraCalibration*, FString> Explicit = ResolveCalibration(Capture, Passed);
	TestTrue(TEXT("A passed calibration wins"), Explicit.HasValue() && Explicit.GetValue() == Passed);

	// Through the entry point the fallback gets past the calibration check to the next one.
	Capture->DepthSequences.Add(NewObject<UImgMediaSource>(Capture));
	const UMetaHumanGenerateDepthAsyncResult* Result = Generate(Capture);
	TestTrue(TEXT("Fallback reaches [DepthAlreadyExists]"), Result->bIsComplete && ErrorHasLabel(Result->Error, ErrorLabel::DepthAlreadyExists));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_DepthAlreadyExists,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.DepthAlreadyExists", TestFlags)

bool FDepthGeneration_DepthAlreadyExists::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = MakeStereoCapture();
	Capture->DepthSequences.Add(NewObject<UImgMediaSource>(Capture));

	const UMetaHumanGenerateDepthAsyncResult* Refused = Generate(Capture, MakeCalibration(2), false);
	TestTrue(TEXT("Existing depth without approval is [DepthAlreadyExists]"), Refused->bIsComplete && ErrorHasLabel(Refused->Error, ErrorLabel::DepthAlreadyExists));
	TestEqual(TEXT("Capture untouched"), Capture->DepthSequences.Num(), 1);

	// With approval it moves on; a transient capture was never saved, so no default frame directory can be derived.
	const UMetaHumanGenerateDepthAsyncResult* Approved = Generate(Capture, MakeCalibration(2), true);
	TestTrue(TEXT("Approved replace reaches the path derivation"), Approved->bIsComplete && ErrorHasLabel(Approved->Error, ErrorLabel::InvalidOutputPath));
	TestTrue(TEXT("Rejected for the frame directory"), Approved->Error.Contains(TEXT("DepthFrameOutputDirectory")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_DefaultPaths,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.DefaultPaths", TestFlags)

bool FDepthGeneration_DefaultPaths::RunTest(const FString& Parameters)
{
	FCaptureInContentFolder Setup(TEXT("DefaultPathsCapture"));
	UCameraCalibration* Calibration = Setup.Capture->CameraCalibrations[0];

	// The package was never saved, so there is no folder on disk to put the frames next to.
	TValueOrError<FDepthGenerationParameters, FString> Unsaved = DeriveParameters(Setup.Capture, Calibration, FMetaHumanDepthGenerationOptions());
	TestTrue(TEXT("Unsaved capture without a frame directory is [InvalidOutputPath]"), Unsaved.HasError() && ErrorHasLabel(Unsaved.GetError(), ErrorLabel::InvalidOutputPath));

	FMetaHumanDepthGenerationOptions Options;
	Options.DepthFrameOutputDirectory = TestFrameDirectory() + TEXT("/");
	Options.bExcludeDepthFilesFromImport = false;

	TValueOrError<FDepthGenerationParameters, FString> Derived = DeriveParameters(Setup.Capture, Calibration, Options);
	if (!TestTrue(TEXT("Parameters derived"), Derived.HasValue()))
	{
		AddInfo(Derived.GetError());
		return false;
	}

	const FDepthGenerationParameters& Request = Derived.GetValue();
	TestEqual(TEXT("Asset name derived from the capture"), Request.DepthAssetName, FString(TEXT("DefaultPathsCapture_DepthSequence")));
	TestEqual(TEXT("Asset folder is the capture's"), Request.PackagePath, FString(TEXT("/Temp/DepthGenerationTest")));
	TestEqual(TEXT("Frame directory without the trailing slash"), Request.ImageSequenceRootPath, TestFrameDirectory());
	TestTrue(TEXT("Calibration passed through"), Request.ReferenceCameraCalibration == Calibration);
	TestFalse(TEXT("Exclude-from-import passed through"), Request.bExcludeDepthFilesFromImport);
	TestFalse(TEXT("The service never saves for this path"), Request.bAutoSaveAssets);

	Options.DepthAssetName = TEXT("Depth_Cap01");
	Options.DepthAssetPackagePath = TEXT("/Game/Footage/");
	TValueOrError<FDepthGenerationParameters, FString> Explicit = DeriveParameters(Setup.Capture, Calibration, Options);
	TestTrue(TEXT("Explicit name kept"), Explicit.HasValue() && Explicit.GetValue().DepthAssetName == TEXT("Depth_Cap01"));
	TestTrue(TEXT("Explicit folder kept without the trailing slash"), Explicit.HasValue() && Explicit.GetValue().PackagePath == TEXT("/Game/Footage"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_InvalidAssetFolder,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.InvalidAssetFolder", TestFlags)

bool FDepthGeneration_InvalidAssetFolder::RunTest(const FString& Parameters)
{
	const TCHAR* Rejected[] = { TEXT("/Temp/Footage"), TEXT("/Engine/Footage"), TEXT("/Memory/Footage"), TEXT("/Script/Footage"), TEXT("/Game/Footage/../../Engine") };
	for (const TCHAR* Folder : Rejected)
	{
		const TOptional<FString> Error = ValidateAssetFolder(Folder);
		TestTrue(FString::Printf(TEXT("'%s' is [InvalidOutputPath]"), Folder), Error.IsSet() && ErrorHasLabel(Error.GetValue(), ErrorLabel::InvalidOutputPath));
	}

	// Content folders pass the root check; whether they are accepted then follows the project's writable-folder filter,
	// which UEFN narrows and a plain project leaves open.
	const TPair<const TCHAR*, const TCHAR*> ContentFolders[] =
	{
		{ TEXT("/Game/Footage/"), TEXT("/Game/Footage") },
		{ TEXT("/Game"), TEXT("/Game") },
		{ TEXT("/MetaHuman/Footage"), TEXT("/MetaHuman/Footage") },
	};
	for (const TPair<const TCHAR*, const TCHAR*>& Folder : ContentFolders)
	{
		const bool bWritable = IAssetTools::Get().AllPassWritableFolderFilter({ FString(Folder.Value) });
		TestEqual(FString::Printf(TEXT("'%s' accepted exactly when the project allows writing there"), Folder.Key),
			!ValidateAssetFolder(Folder.Key).IsSet(), bWritable);
	}

	// Through the entry point: an explicit folder outside the project content is rejected before anything starts.
	FCaptureInContentFolder Setup(TEXT("AssetFolderCapture"));
	FMetaHumanDepthGenerationOptions Options;
	Options.DepthAssetPackagePath = TEXT("/Engine/Footage");
	Options.DepthFrameOutputDirectory = TestFrameDirectory();
	const UMetaHumanGenerateDepthAsyncResult* Explicit = Generate(Setup.Capture, nullptr, false, Options);
	TestTrue(TEXT("Explicit /Engine folder is [InvalidOutputPath]"), Explicit->bIsComplete && ErrorHasLabel(Explicit->Error, ErrorLabel::InvalidOutputPath));

	// The derived default is checked too: this capture lives under /Temp.
	Options.DepthAssetPackagePath.Reset();
	const UMetaHumanGenerateDepthAsyncResult* Derived = Generate(Setup.Capture, nullptr, false, Options);
	TestTrue(TEXT("Derived /Temp folder is [InvalidOutputPath]"), Derived->bIsComplete && ErrorHasLabel(Derived->Error, ErrorLabel::InvalidOutputPath));
	TestTrue(TEXT("Capture untouched"), Setup.Capture->DepthSequences.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_GenerationInProgress,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.GenerationInProgress", TestFlags)

bool FDepthGeneration_GenerationInProgress::RunTest(const FString& Parameters)
{
	FCaptureInContentFolder Setup(TEXT("InProgressCapture"));

	FMetaHumanDepthGenerationOptions Options;
	Options.DepthAssetPackagePath = TEXT("/Game/DepthGenerationTest");
	Options.DepthFrameOutputDirectory = TestFrameDirectory();

	// Holding the mark makes every argument valid yet nothing starts. The mark is checked before the depth plugin.
	const FSoftObjectPath CapturePath(Setup.Capture);
	if (!TestTrue(TEXT("Mark taken"), TryBeginGeneration(CapturePath)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		EndGeneration(CapturePath);
	};

	TestFalse(TEXT("A second mark is refused"), TryBeginGeneration(CapturePath));

	const UMetaHumanGenerateDepthAsyncResult* Result = Generate(Setup.Capture, nullptr, false, Options);
	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [GenerationInProgress]"), ErrorHasLabel(Result->Error, ErrorLabel::GenerationInProgress));
	TestFalse(TEXT("Not rooted"), Result->IsRooted());
	TestTrue(TEXT("Capture untouched"), Setup.Capture->DepthSequences.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_ServiceValidation,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.ServiceValidation", TestFlags)

bool FDepthGeneration_ServiceValidation::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = MakeStereoCapture();

	FDepthGenerationParameters Complete;
	Complete.ReferenceCameraCalibration = MakeCalibration(2);
	Complete.PackagePath = TEXT("/Game/DepthGenerationTest");
	Complete.DepthAssetName = TEXT("Depth");
	Complete.ImageSequenceRootPath = TestFrameDirectory();

	const TOptional<FString> CompleteError = ValidateAgainstService(Capture, Complete);

	if (!IsDepthProcessingAvailable())
	{
		AddWarning(TEXT("The depth processing plugin is not enabled: only the [FaceTrackerPluginMissing] path was checked."));
		TestTrue(TEXT("Without the plugin: [FaceTrackerPluginMissing]"), CompleteError.IsSet() && ErrorHasLabel(CompleteError.GetValue(), ErrorLabel::FaceTrackerPluginMissing));
		return true;
	}

	TestFalse(TEXT("A complete request passes"), CompleteError.IsSet());

	const TOptional<FString> EmptyError = ValidateAgainstService(Capture, FDepthGenerationParameters());
	TestTrue(TEXT("Missing output fields are [InvalidOptions]"), EmptyError.IsSet() && ErrorHasLabel(EmptyError.GetValue(), ErrorLabel::InvalidOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_NullSecondImageSequence,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.NullSecondImageSequence", TestFlags)

bool FDepthGeneration_NullSecondImageSequence::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>();
	Capture->ImageSequences.Add(NewObject<UImgMediaSource>(Capture));
	Capture->ImageSequences.Add(nullptr);

	const UMetaHumanGenerateDepthAsyncResult* Result = Generate(Capture, MakeCalibration(2));
	TestTrue(TEXT("Error is [NotStereoFootage]"), Result->bIsComplete && ErrorHasLabel(Result->Error, ErrorLabel::NotStereoFootage));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_InvalidPassedCalibration,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.InvalidPassedCalibration", TestFlags)

bool FDepthGeneration_InvalidPassedCalibration::RunTest(const FString& Parameters)
{
	UFootageCaptureData* Capture = MakeStereoCapture();
	Capture->CameraCalibrations.Add(MakeCalibration(2));

	UCameraCalibration* Deleted = MakeCalibration(2);
	Deleted->MarkAsGarbage();

	TValueOrError<UCameraCalibration*, FString> Resolved = ResolveCalibration(Capture, Deleted);
	TestTrue(TEXT("A passed but deleted calibration does not fall back"), Resolved.HasError() && ErrorHasLabel(Resolved.GetError(), ErrorLabel::CalibrationMissing));
	return true;
}

// ============================================================
// Async result
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_ResultCancelAndProgress,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.ResultCancelAndProgress", TestFlags)

bool FDepthGeneration_ResultCancelAndProgress::RunTest(const FString& Parameters)
{
	UMetaHumanGenerateDepthAsyncResult* Result = NewObject<UMetaHumanGenerateDepthAsyncResult>();

	TestEqual(TEXT("Progress unknown before the run"), Result->GetProgress(), -1.0f);
	TestFalse(TEXT("Not canceled at first"), Result->ShouldCancel());

	Result->GetProgressState()->Set(0.5f);
	TestEqual(TEXT("Progress readable"), Result->GetProgress(), 0.5f);

	Result->Cancel();
	TestTrue(TEXT("Cancel() is seen by the worker"), Result->ShouldCancel());

	FMetaHumanDepthGenerationResult Value;
	Value.DepthFrameCount = 7;
	AddExpectedError(TEXT("Unable to complete 'MetaHumanGenerateDepthAsyncResult' more than once"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("First completion wins"), Result->SetValue(MoveTemp(Value)));
	TestFalse(TEXT("A second completion is ignored"), Result->SetValue(FMetaHumanDepthGenerationResult()));
	TestEqual(TEXT("Value kept"), Result->Value.DepthFrameCount, 7);
	return true;
}
// ============================================================
// Error classification
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_ClassifyError,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.ClassifyError", TestFlags)

bool FDepthGeneration_ClassifyError::RunTest(const FString& Parameters)
{
	const TPair<EDepthGenerationErrorCode, const TCHAR*> Cases[] =
	{
		{ EDepthGenerationErrorCode::DepthProcessingUnavailable, ErrorLabel::FaceTrackerPluginMissing },
		{ EDepthGenerationErrorCode::InvalidFootage, ErrorLabel::NotStereoFootage },
		{ EDepthGenerationErrorCode::InvalidCalibration, ErrorLabel::CalibrationNotStereo },
		{ EDepthGenerationErrorCode::InvalidParameters, ErrorLabel::InvalidOptions },
		{ EDepthGenerationErrorCode::PipelineFailed, ErrorLabel::PipelineFailed },
		{ EDepthGenerationErrorCode::Canceled, ErrorLabel::Canceled },
		{ EDepthGenerationErrorCode::AssetCreationFailed, ErrorLabel::AssetCreationFailed },
	};

	for (const TPair<EDepthGenerationErrorCode, const TCHAR*>& Case : Cases)
	{
		const FString Classified = ClassifyError(FDepthGenerationError{ Case.Key, TEXT("Service message.") });
		TestTrue(FString::Printf(TEXT("Labelled [%s]"), Case.Value), ErrorHasLabel(Classified, Case.Value));
		TestTrue(FString::Printf(TEXT("[%s] keeps the service message"), Case.Value), Classified.Contains(TEXT("Service message.")));
	}

	TestTrue(TEXT("An empty message still says something"), ClassifyError(FDepthGenerationError{ EDepthGenerationErrorCode::PipelineFailed, FString() }).Len() > FString(TEXT("[PipelineFailed] ")).Len());
	return true;
}

// ============================================================
// Reflected API contract
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthGeneration_ApiContract,
	"MetaHuman.Capture.DepthGenerator.Scripting.GenerateFootageDepth.ApiContract", TestFlags)

bool FDepthGeneration_ApiContract::RunTest(const FString& Parameters)
{
	const UClass* Class = UMetaHumanDepthGenerator::StaticClass();
	TestTrue(TEXT("UMetaHumanDepthGenerator is a toolset provider"), Class->ImplementsInterface(UToolsetProvider::StaticClass()));

	const UFunction* Function = Class->FindFunctionByName(TEXT("GenerateFootageDepth"));
	if (!TestNotNull(TEXT("GenerateFootageDepth exists"), Function))
	{
		return false;
	}

	TestFalse(TEXT("GenerateFootageDepth is not BlueprintCallable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	TestTrue(TEXT("GenerateFootageDepth is static"), Function->HasAnyFunctionFlags(FUNC_Static));
#if WITH_EDITORONLY_DATA
	TestTrue(TEXT("GenerateFootageDepth is PythonCallable"), Function->HasMetaData(TEXT("PythonCallable")));
	TestTrue(TEXT("GenerateFootageDepth is AICallable"), Function->HasMetaData(TEXT("AICallable")));
#endif

	const UFunction* Process = Class->FindFunctionByName(TEXT("Process"));
	TestTrue(TEXT("Process is still BlueprintCallable"), Process && Process->HasAnyFunctionFlags(FUNC_BlueprintCallable));

	const UClass* ResultClass = UMetaHumanGenerateDepthAsyncResult::StaticClass();
	TestNotNull(TEXT("The result has Cancel()"), ResultClass->FindFunctionByName(TEXT("Cancel")));
	TestNotNull(TEXT("The result has GetProgress()"), ResultClass->FindFunctionByName(TEXT("GetProgress")));
	return true;
}

} // namespace UE::MetaHuman::DepthGeneration::Tests

#endif // WITH_AUTOMATION_TESTS
