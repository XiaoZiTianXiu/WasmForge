// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanCalibrationAutoFrameSelector.h"
#include "MetaHumanCalibrationGenerator.h"
#include "MetaHumanCalibrationGeneratorConfig.h"
#include "MetaHumanCalibrationGeneratorOptions.h"
#include "MetaHumanCalibrationGenerationTypes.h"
#include "MetaHumanCalibrationGenerationUtils.h"
#include "MetaHumanCalibrationPatternDetector.h"
#include "Settings/MetaHumanCalibrationGeneratorSettings.h"
#include "CaptureData.h"
#include "ImgMediaSource.h"

#include "Blueprint/ScriptExceptionCapture.h"
#include "Dom/JsonObject.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "UObject/StrongObjectPtr.h"

#include "IImageWrapperModule.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Package.h"

#include <limits>

#if WITH_AUTOMATION_TESTS

namespace UE::MetaHuman::CalibrationGeneration::Tests
{

/**
 * Unit tests for UMetaHumanCalibrationGenerator (GenerateCalibration, DetectCalibrationBoard, the board config files),
 * UMetaHumanCalibrationAutoFrameSelector::ProposeCalibrationFrames, the UI-free Process/Run overloads behind them, the
 * editor-facing Run wrapper and the settings: validation, error classification, struct conversion and the reflected
 * API contract. Rejections settle the result on the calling (game) thread without footage. DetectCalibrationBoard and
 * the pattern detector also run on chessboard frames the tests draw, including a canceled run.
 *
 * NOT covered (needs real stereo chessboard footage): a successful solve and automatic frame selection.
 */

static constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

static bool ErrorHasLabel(const FString& InError, const TCHAR* InLabel)
{
	return InError.StartsWith(FString::Printf(TEXT("[%s]"), InLabel));
}

static bool WriteSyntheticPNG(const FString& InFilePath, int32 InWidth, int32 InHeight)
{
	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));

	FImage Image;
	Image.Init(InWidth, InHeight, ERawImageFormat::G8, EGammaSpace::sRGB);
	FMemory::Memset(Image.RawData.GetData(), 128, Image.RawData.Num());

	TArray64<uint8> CompressedPNG;
	if (!ImageWrapperModule.CompressImage(CompressedPNG, EImageFormat::PNG, Image))
	{
		return false;
	}

	return FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(CompressedPNG.GetData(), CompressedPNG.Num()), *InFilePath);
}

static UImgMediaSource* MakeSyntheticImageSource(const FString& InBaseDir, const FString& InSubDirName, int32 InWidth, int32 InHeight, int32 InNumFrames)
{
	const FString SequenceDir = InBaseDir / InSubDirName;
	IFileManager::Get().MakeDirectory(*SequenceDir, true);

	for (int32 Index = 0; Index < InNumFrames; ++Index)
	{
		if (!WriteSyntheticPNG(SequenceDir / FString::Printf(TEXT("frame_%04d.png"), Index), InWidth, InHeight))
		{
			return nullptr;
		}
	}

	UImgMediaSource* Source = NewObject<UImgMediaSource>();
	Source->SetSequencePath(SequenceDir);
	Source->FrameRateOverride = FFrameRate(30, 1);
	return Source;
}

/** A stereo capture backed by synthetic frames under AutomationTransientDir. Camera B may use a different size. */
static UFootageCaptureData* MakeSyntheticStereoCapture(const FString& InBaseDir, FIntVector2 InSizeA, FIntVector2 InSizeB, int32 InNumFrames)
{
	UImgMediaSource* CameraA = MakeSyntheticImageSource(InBaseDir, TEXT("CameraA"), InSizeA.X, InSizeA.Y, InNumFrames);
	UImgMediaSource* CameraB = MakeSyntheticImageSource(InBaseDir, TEXT("CameraB"), InSizeB.X, InSizeB.Y, InNumFrames);
	if (!CameraA || !CameraB)
	{
		return nullptr;
	}

	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>();
	Capture->ImageSequences.Add(CameraA);
	Capture->ImageSequences.Add(CameraB);
	return Capture;
}

static FString MakeTestDir(const TCHAR* InName)
{
	return FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("CalibrationGeneration") / InName);
}

// ============================================================
// Validation through the entry points
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_GenerateNullCapture,
	"MetaHuman.Calibration.Scripting.Generator.GenerateCalibration.NullCapture", TestFlags)

bool FCalibrationGeneration_GenerateNullCapture::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrateAsyncResult* Result = UMetaHumanCalibrationGenerator::GenerateCalibration(nullptr, FMetaHumanCalibrationBoardConfig(), FMetaHumanCalibrationGenerateParams());

	if (!TestNotNull(TEXT("Result"), Result))
	{
		return false;
	}

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [InvalidCaptureData]"), ErrorHasLabel(Result->Error, UE::MetaHuman::CalibrationGeneration::ErrorLabel::InvalidCaptureData));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_GenerateMonoCapture,
	"MetaHuman.Calibration.Scripting.Generator.GenerateCalibration.MonoCapture", TestFlags)

bool FCalibrationGeneration_GenerateMonoCapture::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrateAsyncResult* Result = UMetaHumanCalibrationGenerator::GenerateCalibration(NewObject<UFootageCaptureData>(), FMetaHumanCalibrationBoardConfig(), FMetaHumanCalibrationGenerateParams());

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [InvalidCaptureData]"), ErrorHasLabel(Result->Error, UE::MetaHuman::CalibrationGeneration::ErrorLabel::InvalidCaptureData));
	TestTrue(TEXT("Error names the camera count"), Result->Error.Contains(TEXT("2 camera streams")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ProposeNullCapture,
	"MetaHuman.Calibration.Scripting.AutoFrameSelector.ProposeCalibrationFrames.NullCapture", TestFlags)

bool FCalibrationGeneration_ProposeNullCapture::RunTest(const FString& Parameters)
{
	UMetaHumanProposeFramesAsyncResult* Result = UMetaHumanCalibrationAutoFrameSelector::ProposeCalibrationFrames(nullptr, FMetaHumanCalibrationBoardConfig(), FMetaHumanCalibrationGenerateParams());

	if (!TestNotNull(TEXT("Result"), Result))
	{
		return false;
	}

	TestTrue(TEXT("Rejection settles before returning"), Result->bIsComplete);
	TestTrue(TEXT("Error is [InvalidCaptureData]"), ErrorHasLabel(Result->Error, UE::MetaHuman::CalibrationGeneration::ErrorLabel::InvalidCaptureData));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ProposeIgnoresGenerateOnlyOptions,
	"MetaHuman.Calibration.Scripting.AutoFrameSelector.ProposeCalibrationFrames.IgnoresGenerateOnlyOptions", TestFlags)

bool FCalibrationGeneration_ProposeIgnoresGenerateOnlyOptions::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	FMetaHumanCalibrationGenerateParams TooFewFrames;
	TooFewFrames.SelectedFrames = { 1 };

	FMetaHumanCalibrationGenerateParams BadName;
	BadName.AssetName = TEXT("Not/A/Name");

	FMetaHumanCalibrationGenerateParams BadPath;
	BadPath.PackagePath = TEXT("C:/NotAContentPath");

	// One Generate-only field per case, through the real entry points: the arguments are checked before the capture,
	// so Propose reaching the null-capture check shows it skipped the field, while Generate rejects it first.
	const TPair<const TCHAR*, const FMetaHumanCalibrationGenerateParams*> Cases[] =
	{
		{ ErrorLabel::InvalidOptions, &TooFewFrames },
		{ ErrorLabel::InvalidOutputPath, &BadName },
		{ ErrorLabel::InvalidOutputPath, &BadPath },
	};

	for (const TPair<const TCHAR*, const FMetaHumanCalibrationGenerateParams*>& Case : Cases)
	{
		const UMetaHumanProposeFramesAsyncResult* Proposed = UMetaHumanCalibrationAutoFrameSelector::ProposeCalibrationFrames(nullptr, FMetaHumanCalibrationBoardConfig(), *Case.Value);
		TestTrue(TEXT("Propose skips the Generate-only field"), Proposed->bIsComplete && ErrorHasLabel(Proposed->Error, ErrorLabel::InvalidCaptureData));

		const UMetaHumanCalibrateAsyncResult* Generated = UMetaHumanCalibrationGenerator::GenerateCalibration(nullptr, FMetaHumanCalibrationBoardConfig(), *Case.Value);
		TestTrue(FString::Printf(TEXT("Generate reports [%s]"), Case.Key), Generated->bIsComplete && ErrorHasLabel(Generated->Error, Case.Key));
	}
	return true;
}

// ============================================================
// Argument validation
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ValidateBoard,
	"MetaHuman.Calibration.Scripting.Generator.Params.Validate.Board", TestFlags)

bool FCalibrationGeneration_ValidateBoard::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FMetaHumanCalibrationGenerateParams Options;

	auto ExpectBoardError = [this, &Options](int32 InWidth, int32 InHeight, float InSquareSize, const TCHAR* InWhat)
	{
		FMetaHumanCalibrationBoardConfig Board;
		Board.BoardPatternWidth = InWidth;
		Board.BoardPatternHeight = InHeight;
		Board.BoardSquareSizeCm = InSquareSize;

		TOptional<FString> Error = ValidateCommonArguments(Board, Options);
		TestTrue(FString::Printf(TEXT("%s is rejected as [InvalidBoardConfig]"), InWhat), Error.IsSet() && ErrorHasLabel(Error.GetValue(), ErrorLabel::InvalidBoardConfig));
	};

	ExpectBoardError(0, 16, 0.75f, TEXT("Zero width"));
	ExpectBoardError(11, -1, 0.75f, TEXT("Negative height"));
	ExpectBoardError(11, 16, 0.0f, TEXT("Zero square size"));
	ExpectBoardError(11, 16, std::numeric_limits<float>::quiet_NaN(), TEXT("NaN square size"));
	ExpectBoardError(10, 10, 0.75f, TEXT("Square board"));
	ExpectBoardError(11, 9, 0.75f, TEXT("Same-parity board"));

	TestFalse(TEXT("Default 11x16 board is valid"), ValidateCommonArguments(FMetaHumanCalibrationBoardConfig(), Options).IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ValidateOptions,
	"MetaHuman.Calibration.Scripting.Generator.Params.Validate.Options", TestFlags)

bool FCalibrationGeneration_ValidateOptions::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FMetaHumanCalibrationBoardConfig Board;

	// The argument checks GenerateCalibration runs, in its order.
	auto ValidateForGenerate = [&Board](const FMetaHumanCalibrationGenerateParams& InOptions)
	{
		TOptional<FString> Error = ValidateCommonArguments(Board, InOptions);
		return Error ? Error : ValidateGenerateArguments(InOptions);
	};

	auto ExpectError = [this, &ValidateForGenerate](const FMetaHumanCalibrationGenerateParams& InOptions, const TCHAR* InLabel, const TCHAR* InWhat)
	{
		TOptional<FString> Error = ValidateForGenerate(InOptions);
		TestTrue(FString::Printf(TEXT("%s is rejected as [%s]"), InWhat, InLabel), Error.IsSet() && ErrorHasLabel(Error.GetValue(), InLabel));
	};

	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.RegionCameraA.MinX = -0.1f;
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Region below 0"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.RegionCameraB.MaxY = 1.5f;
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Region above 1"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.RegionCameraA.MinX = 0.6f;
		Options.RegionCameraA.MaxX = 0.4f;
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Inverted region"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.MaximumEdgeBlurPercent = 0.0f;
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Zero edge blur"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.MaximumEdgeBlurPercent = 101.0f;
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Edge blur above 100"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.SelectedFrames = { 0, 10 };
		ExpectError(Options, ErrorLabel::InvalidOptions, TEXT("Two selected frames"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.AssetName = TEXT("CC/Bad.Name");
		ExpectError(Options, ErrorLabel::InvalidOutputPath, TEXT("Asset name with path characters"));
	}
	{
		FMetaHumanCalibrationGenerateParams Options;
		Options.PackagePath = TEXT("D:/Captures/Calibration");
		ExpectError(Options, ErrorLabel::InvalidOutputPath, TEXT("Filesystem package path"));
	}

	{
		FMetaHumanCalibrationGenerateParams Options;
		TestFalse(TEXT("Empty SelectedFrames (automatic selection) is valid"), ValidateForGenerate(Options).IsSet());

		Options.SelectedFrames = { 0, 10, 20 };
		Options.PackagePath = TEXT("/Game");
		Options.AssetName = TEXT("CC_Valid");
		TestFalse(TEXT("Three frames, /Game and a plain name are valid"), ValidateForGenerate(Options).IsSet());
	}

	return true;
}

// ============================================================
// Capture validation (synthetic footage)
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ValidateCaptureDifferentResolutions,
	"MetaHuman.Calibration.Scripting.Generator.Params.Validate.CaptureDifferentResolutions", TestFlags)

bool FCalibrationGeneration_ValidateCaptureDifferentResolutions::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FString TestDir = MakeTestDir(TEXT("DifferentResolutions"));
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*TestDir, false, true); };

	UFootageCaptureData* Capture = MakeSyntheticStereoCapture(TestDir, FIntVector2(64, 48), FIntVector2(32, 24), 3);
	if (!TestNotNull(TEXT("Synthetic capture"), Capture))
	{
		return false;
	}

	TValueOrError<FCaptureInfo, FString> Info = ValidateCapture(Capture);
	if (!TestFalse(TEXT("Cameras with different resolutions are accepted"), Info.HasError()))
	{
		AddInfo(Info.GetError());
		return false;
	}

	TestTrue(TEXT("Camera A size"), Info.GetValue().CameraASize == FIntVector2(64, 48));
	TestTrue(TEXT("Camera B size"), Info.GetValue().CameraBSize == FIntVector2(32, 24));
	TestEqual(TEXT("Shared frame count"), Info.GetValue().SharedFrameCount, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ValidateCaptureFrameRange,
	"MetaHuman.Calibration.Scripting.Generator.Params.Validate.CaptureFrameRange", TestFlags)

bool FCalibrationGeneration_ValidateCaptureFrameRange::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FString TestDir = MakeTestDir(TEXT("FrameRange"));
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*TestDir, false, true); };

	UFootageCaptureData* Capture = MakeSyntheticStereoCapture(TestDir, FIntVector2(64, 48), FIntVector2(64, 48), 4);
	if (!TestNotNull(TEXT("Synthetic capture"), Capture))
	{
		return false;
	}

	TValueOrError<FCaptureInfo, FString> Info = ValidateCapture(Capture);
	if (!TestFalse(TEXT("Capture is valid"), Info.HasError()))
	{
		AddInfo(Info.GetError());
		return false;
	}

	const int32 SharedFrameCount = Info.GetValue().SharedFrameCount;
	TestFalse(TEXT("Indices within the shared frames are accepted"), ValidateSelectedFrames({ 0, 1, 3 }, SharedFrameCount).IsSet());

	TOptional<FString> OutOfRange = ValidateSelectedFrames({ 0, 1, 4 }, SharedFrameCount);
	TestTrue(TEXT("Index past the shared frames is [InvalidOptions]"), OutOfRange.IsSet() && ErrorHasLabel(OutOfRange.GetValue(), ErrorLabel::InvalidOptions));

	TOptional<FString> Negative = ValidateSelectedFrames({ -1, 0, 1 }, SharedFrameCount);
	TestTrue(TEXT("Negative index is [InvalidOptions]"), Negative.IsSet() && ErrorHasLabel(Negative.GetValue(), ErrorLabel::InvalidOptions));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ValidateCaptureZeroFrameRate,
	"MetaHuman.Calibration.Scripting.Generator.Params.Validate.CaptureZeroFrameRate", TestFlags)

bool FCalibrationGeneration_ValidateCaptureZeroFrameRate::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FString TestDir = MakeTestDir(TEXT("ZeroFrameRate"));
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*TestDir, false, true); };

	UFootageCaptureData* Capture = MakeSyntheticStereoCapture(TestDir, FIntVector2(64, 48), FIntVector2(64, 48), 3);
	if (!TestNotNull(TEXT("Synthetic capture"), Capture))
	{
		return false;
	}

	Capture->ImageSequences[1]->FrameRateOverride = FFrameRate(0, 1);

	TValueOrError<FCaptureInfo, FString> Info = ValidateCapture(Capture);
	TestTrue(TEXT("Zero frame rate is [ZeroOrBadFrameRate]"), Info.HasError() && ErrorHasLabel(Info.GetError(), ErrorLabel::ZeroOrBadFrameRate));

	Capture->ImageSequences[1]->FrameRateOverride = FFrameRate(-30, 1);
	TValueOrError<FCaptureInfo, FString> NegativeInfo = ValidateCapture(Capture);
	TestTrue(TEXT("Negative frame rate is [ZeroOrBadFrameRate]"), NegativeInfo.HasError() && ErrorHasLabel(NegativeInfo.GetError(), ErrorLabel::ZeroOrBadFrameRate));
	return true;
}

// ============================================================
// Error classification and conversion
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ClassifyGeneratorError,
	"MetaHuman.Calibration.Scripting.Generator.Params.ClassifyGeneratorError", TestFlags)

bool FCalibrationGeneration_ClassifyGeneratorError::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	auto ExpectLabel = [this](EMetaHumanCalibrationGeneratorErrorCode InCode, const TCHAR* InLabel)
	{
		FMetaHumanCalibrationGeneratorError Error;
		Error.Code = InCode;
		Error.Message = TEXT("Detail.");

		const FString Classified = ClassifyGeneratorError(Error);
		TestTrue(FString::Printf(TEXT("Code %d maps to [%s] (got '%s')"), static_cast<int32>(InCode), InLabel, *Classified), ErrorHasLabel(Classified, InLabel));
	};

	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::InvalidConfig, ErrorLabel::InvalidBoardConfig);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData, ErrorLabel::InvalidCaptureData);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::InvalidOptions, ErrorLabel::InvalidOptions);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::FrameResolutionFailed, ErrorLabel::FrameResolutionFailed);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::NoMatchingFrames, ErrorLabel::NoMatchingFrames);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::InsufficientFrames, ErrorLabel::ChessboardNotFound);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::CalibrationFailed, ErrorLabel::SolverError);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::AssetCreationFailed, ErrorLabel::AssetCreationFailed);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::Canceled, ErrorLabel::Canceled);
	ExpectLabel(EMetaHumanCalibrationGeneratorErrorCode::Unknown, ErrorLabel::SolverError);

	FMetaHumanCalibrationGeneratorError Empty;
	Empty.Code = EMetaHumanCalibrationGeneratorErrorCode::CalibrationFailed;
	TestTrue(TEXT("An empty generator message still yields a message"), ClassifyGeneratorError(Empty).Len() > FString(TEXT("[SolverError] ")).Len());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_PixelizeRegion,
	"MetaHuman.Calibration.Scripting.Generator.Params.PixelizeRegion", TestFlags)

bool FCalibrationGeneration_PixelizeRegion::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	FMetaHumanCalibrationRegionOfInterest Region;
	Region.MinX = 0.25f;
	Region.MinY = 0.5f;
	Region.MaxX = 0.75f;
	Region.MaxY = 1.0f;

	const FMetaHumanAreaOfInterest Area = PixelizeRegion(Region, FIntVector2(1000, 800));
	TestTrue(TEXT("Top left"), Area.TopLeft == FVector2D(250.0, 400.0));
	TestTrue(TEXT("Bottom right"), Area.BottomRight == FVector2D(750.0, 800.0));

	const FMetaHumanAreaOfInterest Full = PixelizeRegion(FMetaHumanCalibrationRegionOfInterest(), FIntVector2(1296, 2048));
	TestTrue(TEXT("Default region covers the frame (top left)"), Full.TopLeft == FVector2D::ZeroVector);
	TestTrue(TEXT("Default region covers the frame (bottom right)"), Full.BottomRight == FVector2D(1296.0, 2048.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_BuildGeneratorObjects,
	"MetaHuman.Calibration.Scripting.Generator.Params.BuildGeneratorObjects", TestFlags)

bool FCalibrationGeneration_BuildGeneratorObjects::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	FMetaHumanCalibrationBoardConfig Board;
	Board.BoardPatternWidth = 9;
	Board.BoardPatternHeight = 12;
	Board.BoardSquareSizeCm = 1.5f;

	const UMetaHumanCalibrationGeneratorConfig* Config = BuildGeneratorConfig(Board);
	TestEqual(TEXT("Config width"), Config->BoardPatternWidth, 9);
	TestEqual(TEXT("Config height"), Config->BoardPatternHeight, 12);
	TestEqual(TEXT("Config square size"), Config->BoardSquareSize, 1.5f);

	UFootageCaptureData* Capture = NewObject<UFootageCaptureData>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UFootageCaptureData::StaticClass(), TEXT("GenerationTestCapture")));

	FCaptureInfo Info;
	Info.CameraASize = FIntVector2(100, 200);
	Info.CameraBSize = FIntVector2(300, 400);

	{
		const UMetaHumanCalibrationGeneratorOptions* Options = BuildGeneratorOptions(Capture, FMetaHumanCalibrationGenerateParams(), Info);
		TestEqual(TEXT("Default asset name"), Options->AssetName, FString::Printf(TEXT("CC_%s"), *Capture->GetName()));
		TestEqual(TEXT("Default package path is the capture's folder"), Options->PackagePath.Path, FPackageName::GetLongPackagePath(Capture->GetPackage()->GetName()));
		TestTrue(TEXT("Default leaves SelectedFrames empty for automatic selection"), Options->SelectedFrames.IsEmpty());
		TestFalse(TEXT("The operation's folder-wide save is always off; GenerateCalibration saves what it created"), Options->bAutoSaveAssets);

		if (TestEqual(TEXT("One area of interest per camera"), Options->AreaOfInterestsForCameras.Num(), 2))
		{
			TestTrue(TEXT("Camera A area spans its frame"), Options->AreaOfInterestsForCameras[0].BottomRight == FVector2D(100.0, 200.0));
			TestTrue(TEXT("Camera B area spans its frame"), Options->AreaOfInterestsForCameras[1].BottomRight == FVector2D(300.0, 400.0));
		}
	}

	{
		FMetaHumanCalibrationGenerateParams Custom;
		Custom.AssetName = TEXT("CC_Custom");
		Custom.PackagePath = TEXT("/Game/Calibration/");
		Custom.SelectedFrames = { 3, 7, 11 };
		Custom.MaximumEdgeBlurPercent = 12.0f;
		Custom.bAutoSaveAssets = false;

		const UMetaHumanCalibrationGeneratorOptions* Options = BuildGeneratorOptions(Capture, Custom, Info);
		TestEqual(TEXT("Custom asset name"), Options->AssetName, FString(TEXT("CC_Custom")));
		TestEqual(TEXT("Custom package path, trailing slash removed"), Options->PackagePath.Path, FString(TEXT("/Game/Calibration")));
		TestTrue(TEXT("Selected frames"), Options->SelectedFrames == TArray<int32>{ 3, 7, 11 });
		TestEqual(TEXT("Edge blur"), Options->MaximumEdgeBlurPercent, 12.0f);
		TestFalse(TEXT("The operation's folder-wide save stays off"), Options->bAutoSaveAssets);
	}

	return true;
}

// ============================================================
// Async result and reflected API contract
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ResultCancel,
	"MetaHuman.Calibration.Scripting.Generator.AsyncResult.Cancel", TestFlags)

bool FCalibrationGeneration_ResultCancel::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrateAsyncResult* Result = NewObject<UMetaHumanCalibrateAsyncResult>();
	TestFalse(TEXT("Not canceled initially"), Result->ShouldCancel());

	Result->Cancel();
	TestTrue(TEXT("Cancel() requests cancellation"), Result->ShouldCancel());
	TestFalse(TEXT("Cancel() alone does not complete the result"), Result->bIsComplete);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ResultProgress,
	"MetaHuman.Calibration.Scripting.Generator.AsyncResult.Progress", TestFlags)

bool FCalibrationGeneration_ResultProgress::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	UMetaHumanProposeFramesAsyncResult* Result = NewObject<UMetaHumanProposeFramesAsyncResult>();
	const FMetaHumanCalibrationCallbacks Callbacks = MakeProgressCallbacks(Result, nullptr);
	TestEqual(TEXT("Unknown before the frame count is reported"), Result->GetProgress(), -1.0f);

	Callbacks.OnInitialized(10);
	TestEqual(TEXT("Zero once the frame count is known"), Result->GetProgress(), 0.0f);

	Callbacks.OnProgress(5);
	TestEqual(TEXT("Half way"), Result->GetProgress(), 0.5f);

	Callbacks.OnProgress(3);
	TestEqual(TEXT("A late report from another worker does not move it back"), Result->GetProgress(), 0.5f);

	Callbacks.OnProgress(12);
	TestEqual(TEXT("Clamped to 1"), Result->GetProgress(), 1.0f);

	Callbacks.OnInitialized(4);
	TestEqual(TEXT("A new stage restarts progress"), Result->GetProgress(), 0.0f);

	TestFalse(TEXT("Not canceled initially"), Callbacks.ShouldCancel());
	Result->Cancel();
	TestTrue(TEXT("Cancel() reaches the callbacks"), Callbacks.ShouldCancel());
	return true;
}

// ============================================================
// UI-free operations and the editor-facing wrapper
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_SelectorRunTypedErrors,
	"MetaHuman.Calibration.Scripting.AutoFrameSelector.Run.TypedErrors", TestFlags)

bool FCalibrationGeneration_SelectorRunTypedErrors::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrationAutoFrameSelector* Selector = NewObject<UMetaHumanCalibrationAutoFrameSelector>();
	UMetaHumanCalibrationGeneratorConfig* Config = BuildGeneratorConfig(FMetaHumanCalibrationBoardConfig());
	UMetaHumanCalibrationGeneratorOptions* Options = NewObject<UMetaHumanCalibrationGeneratorOptions>();

	auto ExpectCode = [this](const TValueOrError<TArray<int32>, FMetaHumanCalibrationGeneratorError>& InResult, EMetaHumanCalibrationGeneratorErrorCode InCode, const TCHAR* InWhat)
	{
		TestTrue(FString::Printf(TEXT("%s fails with code %d"), InWhat, static_cast<int32>(InCode)),
			InResult.HasError() && InResult.GetError().Code == InCode && !InResult.GetError().Message.IsEmpty());
	};

	ExpectCode(Selector->Run(nullptr, Config, Options, FMetaHumanCalibrationCallbacks()), EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData, TEXT("Null capture"));
	ExpectCode(Selector->Run(NewObject<UFootageCaptureData>(), Config, Options, FMetaHumanCalibrationCallbacks()), EMetaHumanCalibrationGeneratorErrorCode::InvalidCaptureData, TEXT("Mono capture"));
	ExpectCode(Selector->Run(NewObject<UFootageCaptureData>(), nullptr, Options, FMetaHumanCalibrationCallbacks()), EMetaHumanCalibrationGeneratorErrorCode::InvalidConfig, TEXT("Null config"));
	ExpectCode(Selector->Run(NewObject<UFootageCaptureData>(), Config, nullptr, FMetaHumanCalibrationCallbacks()), EMetaHumanCalibrationGeneratorErrorCode::InvalidOptions, TEXT("Null options"));

	FMetaHumanCalibrationCallbacks CancelNow;
	CancelNow.ShouldCancel = []() { return true; };
	ExpectCode(Selector->Run(nullptr, Config, Options, CancelNow), EMetaHumanCalibrationGeneratorErrorCode::Canceled, TEXT("Cancel before start"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_SelectorRunEditorWrapper,
	"MetaHuman.Calibration.Scripting.AutoFrameSelector.Run.EditorWrapper", TestFlags)

bool FCalibrationGeneration_SelectorRunEditorWrapper::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrationAutoFrameSelector* Selector = NewObject<UMetaHumanCalibrationAutoFrameSelector>();

	AddExpectedError(TEXT("Invalid Capture Data asset provided"), EAutomationExpectedErrorFlags::Contains);

	const TArray<int32> Frames = Selector->Run(nullptr, BuildGeneratorConfig(FMetaHumanCalibrationBoardConfig()), NewObject<UMetaHumanCalibrationGeneratorOptions>());
	TestTrue(TEXT("The Blueprint Run still returns an empty array and logs the reason"), Frames.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_GeneratorProcessCanceled,
	"MetaHuman.Calibration.Scripting.Generator.Process.CanceledBeforeStart", TestFlags)

bool FCalibrationGeneration_GeneratorProcessCanceled::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrationGenerator* Generator = NewObject<UMetaHumanCalibrationGenerator>();

	bool bStageReported = false;
	FMetaHumanCalibrationCallbacks Callbacks;
	Callbacks.ShouldCancel = []() { return true; };
	Callbacks.OnStageChanged = [&bStageReported](EMetaHumanCalibrationStage) { bStageReported = true; };

	AddExpectedMessagePlain(TEXT("Calibration was canceled before it finished."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestFalse(TEXT("Process fails when canceled"), Generator->Process(NewObject<UFootageCaptureData>(), NewObject<UMetaHumanCalibrationGeneratorOptions>(), Callbacks));
	TestTrue(TEXT("Error code is Canceled"), Generator->GetLastErrorStruct().Code == EMetaHumanCalibrationGeneratorErrorCode::Canceled);
	TestFalse(TEXT("No stage started"), bStageReported);
	return true;
}

// ============================================================
// DetectCalibrationBoard (async, on drawn chessboard frames)
// ============================================================

namespace DetectBoard
{
	// An 11 x 16 board of 40 px squares inset by 100 px in a 640 x 840 image, so its 10 x 15 inner corners sit at
	// 100 + 40 * k. The test pins a 4 x 3 coverage grid (160 x 280 px cells), whose edges then fall midway between
	// corners, 20 px from the nearest one, so every corner lands in a known cell.
	constexpr int32 SquaresX = 11;
	constexpr int32 SquaresY = 16;
	constexpr int32 SquarePixels = 40;
	constexpr int32 Inset = 100;
	constexpr int32 ImageWidth = SquaresX * SquarePixels + 2 * Inset;
	constexpr int32 ImageHeight = SquaresY * SquarePixels + 2 * Inset;
	constexpr int32 InnerCorners = (SquaresX - 1) * (SquaresY - 1);

	// The settings the test pins, and the corners each cell of that grid then holds, row by row.
	constexpr float PinnedScaleFactor = 1.0f;
	const FIntVector2 PinnedCoverageMap(4, 3);
	constexpr int32 PinnedNumberOfPointsThreshold = 16;
	const TArray<int32> ExpectedCoverage = { 4, 16, 16, 4, 7, 28, 28, 7, 4, 16, 16, 4 };

	enum class EFrame : uint8 { Board, BlurredBoard, Blank };

	static FMetaHumanCalibrationBoardConfig Board()
	{
		FMetaHumanCalibrationBoardConfig Config;
		Config.BoardPatternWidth = SquaresX;
		Config.BoardPatternHeight = SquaresY;
		Config.BoardSquareSizeCm = 1.0f;
		return Config;
	}

	static void BoxBlur(FImage& InOutImage)
	{
		constexpr int32 Radius = 6;
		constexpr int32 WindowSize = 2 * Radius + 1;
		TArray64<uint8> Source = InOutImage.RawData;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const bool bHorizontal = Pass == 0;
			for (int32 Y = 0; Y < InOutImage.SizeY; ++Y)
			{
				for (int32 X = 0; X < InOutImage.SizeX; ++X)
				{
					int32 Sum = 0;
					for (int32 Offset = -Radius; Offset <= Radius; ++Offset)
					{
						const int32 SampleX = bHorizontal ? FMath::Clamp(X + Offset, 0, InOutImage.SizeX - 1) : X;
						const int32 SampleY = bHorizontal ? Y : FMath::Clamp(Y + Offset, 0, InOutImage.SizeY - 1);
						Sum += Source[static_cast<int64>(SampleY) * InOutImage.SizeX + SampleX];
					}
					InOutImage.RawData[static_cast<int64>(Y) * InOutImage.SizeX + X] = static_cast<uint8>(Sum / WindowSize);
				}
			}
			Source = InOutImage.RawData;
		}
	}

	static bool WriteFrame(const FString& InFilePath, EFrame InFrame)
	{
		FImage Image;
		Image.Init(ImageWidth, ImageHeight, ERawImageFormat::G8, EGammaSpace::sRGB);
		FMemory::Memset(Image.RawData.GetData(), 255, Image.RawData.Num());

		if (InFrame != EFrame::Blank)
		{
			for (int32 Y = 0; Y < SquaresY * SquarePixels; ++Y)
			{
				for (int32 X = 0; X < SquaresX * SquarePixels; ++X)
				{
					if (((X / SquarePixels) + (Y / SquarePixels)) % 2 == 0)
					{
						Image.RawData[static_cast<int64>(Y + Inset) * ImageWidth + X + Inset] = 0;
					}
				}
			}
		}

		if (InFrame == EFrame::BlurredBoard)
		{
			BoxBlur(Image);
		}

		IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
		TArray64<uint8> CompressedPNG;
		return ImageWrapperModule.CompressImage(CompressedPNG, EImageFormat::PNG, Image)
			&& FFileHelper::SaveArrayToFile(TArrayView64<const uint8>(CompressedPNG.GetData(), CompressedPNG.Num()), *InFilePath);
	}

	/** A stereo capture whose frame N shows InFrames[N].Key to camera A and InFrames[N].Value to camera B. */
	static UFootageCaptureData* MakeCapture(const FString& InBaseDir, const TArray<TPair<EFrame, EFrame>>& InFrames)
	{
		UFootageCaptureData* Capture = NewObject<UFootageCaptureData>();
		for (int32 Camera = 0; Camera < 2; ++Camera)
		{
			const FString SequenceDir = InBaseDir / (Camera == 0 ? TEXT("CameraA") : TEXT("CameraB"));
			IFileManager::Get().MakeDirectory(*SequenceDir, true);
			for (int32 Index = 0; Index < InFrames.Num(); ++Index)
			{
				if (!WriteFrame(SequenceDir / FString::Printf(TEXT("frame_%04d.png"), Index), Camera == 0 ? InFrames[Index].Key : InFrames[Index].Value))
				{
					return nullptr;
				}
			}

			UImgMediaSource* Source = NewObject<UImgMediaSource>();
			Source->SetSequencePath(SequenceDir);
			Source->FrameRateOverride = FFrameRate(30, 1);
			Capture->ImageSequences.Add(Source);
		}
		return Capture;
	}

	/** Runs InThen once InResult completes, or fails the test after 120 s. */
	static void WaitFor(FAutomationTestBase* InTest, UMetaHumanDetectBoardAsyncResult* InResult, TFunction<void(const UMetaHumanDetectBoardAsyncResult&)>&& InThen)
	{
		const double Deadline = FPlatformTime::Seconds() + 120.0;
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
			[InTest, Result = TStrongObjectPtr<UMetaHumanDetectBoardAsyncResult>(InResult), Then = MoveTemp(InThen), Deadline]()
			{
				if (Result->bIsComplete)
				{
					Then(*Result);
					return true;
				}
				if (FPlatformTime::Seconds() > Deadline)
				{
					InTest->AddError(TEXT("DetectCalibrationBoard did not complete within 120 s"));
					return true;
				}
				return false;
			}));
	}


	/** Pins the settings detection reads, so drawn frames give known results. Restore puts the user's values back. */
	struct FPinnedSettings
	{
		float ScaleFactor = 0.0f;
		FIntVector2 CoverageMap;
		int32 NumberOfPointsThreshold = 0;

		FPinnedSettings()
		{
			UMetaHumanCalibrationGeneratorSettings* Settings = GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>();
			ScaleFactor = Settings->ScaleFactor;
			CoverageMap = Settings->CoverageMap;
			NumberOfPointsThreshold = Settings->NumberOfPointsThreshold;

			Settings->ScaleFactor = PinnedScaleFactor;
			Settings->CoverageMap = PinnedCoverageMap;
			Settings->NumberOfPointsThreshold = PinnedNumberOfPointsThreshold;
		}

		void Restore() const
		{
			UMetaHumanCalibrationGeneratorSettings* Settings = GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>();
			Settings->ScaleFactor = ScaleFactor;
			Settings->CoverageMap = CoverageMap;
			Settings->NumberOfPointsThreshold = NumberOfPointsThreshold;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_DetectBoardRejects,
	"MetaHuman.Calibration.Scripting.Generator.DetectCalibrationBoard.Rejects", TestFlags)

bool FCalibrationGeneration_DetectBoardRejects::RunTest(const FString& Parameters)
{
	auto ExpectRejected = [this](const UMetaHumanDetectBoardAsyncResult* InResult, const TCHAR* InLabel, const TCHAR* InContains, const TCHAR* InWhat)
	{
		TestTrue(FString::Printf(TEXT("%s settles at once with [%s]"), InWhat, InLabel), InResult->bIsComplete && ErrorHasLabel(InResult->Error, InLabel));
		TestTrue(FString::Printf(TEXT("%s: '%s' mentions '%s'"), InWhat, *InResult->Error, InContains), InResult->Error.Contains(InContains));
	};

	FMetaHumanCalibrationBoardConfig Symmetric = DetectBoard::Board();
	Symmetric.BoardPatternHeight = Symmetric.BoardPatternWidth;
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(nullptr, Symmetric, { 0 }), ErrorLabel::InvalidBoardConfig, TEXT("BoardConfig is symmetrical"), TEXT("Symmetric board"));
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(nullptr, DetectBoard::Board(), { 0 }, 0.0f), ErrorLabel::InvalidOptions, TEXT("MaximumEdgeBlurPercent"), TEXT("Zero edge blur"));
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(nullptr, DetectBoard::Board(), {}), ErrorLabel::InvalidOptions, TEXT("FrameIndices is empty"), TEXT("No frames"));
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(nullptr, DetectBoard::Board(), { 0 }), ErrorLabel::InvalidCaptureData, TEXT("capture data asset is null"), TEXT("Null capture"));

	const FString TestDir = MakeTestDir(TEXT("DetectBoardRejects"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	};
	UFootageCaptureData* Capture = MakeSyntheticStereoCapture(TestDir, FIntVector2(64, 48), FIntVector2(64, 48), 3);
	if (!TestNotNull(TEXT("Synthetic capture"), Capture) || !Capture)
	{
		return false;
	}
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture, DetectBoard::Board(), { 1, 3 }), ErrorLabel::InvalidOptions,
		TEXT("FrameIndices contains frame index 3, but the two cameras share 3 frames"), TEXT("Frame out of range"));

	// A script can set the settings in memory beyond what Project Settings allows.
	const DetectBoard::FPinnedSettings Pinned;
	ON_SCOPE_EXIT
	{
		Pinned.Restore();
	};
	UMetaHumanCalibrationGeneratorSettings* Settings = GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>();

	Settings->ScaleFactor = 0.0f;
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture, DetectBoard::Board(), { 0 }), ErrorLabel::InvalidOptions,
		TEXT("Scale Factor must be 0.1 to 1.0"), TEXT("Zero Scale Factor"));
	Settings->ScaleFactor = DetectBoard::PinnedScaleFactor;

	Settings->CoverageMap = FIntVector2(0, 3);
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture, DetectBoard::Board(), { 0 }), ErrorLabel::InvalidOptions,
		TEXT("Coverage Map X must be 1 to 64"), TEXT("Zero-wide Coverage Map"));
	Settings->CoverageMap = DetectBoard::PinnedCoverageMap;

	Settings->NumberOfPointsThreshold = 0;
	ExpectRejected(UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture, DetectBoard::Board(), { 0 }), ErrorLabel::InvalidOptions,
		TEXT("Number Of Points Threshold must be at least 1"), TEXT("Zero Number Of Points Threshold"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_DetectBoardFrames,
	"MetaHuman.Calibration.Scripting.Generator.DetectCalibrationBoard.Frames", TestFlags)

bool FCalibrationGeneration_DetectBoardFrames::RunTest(const FString& Parameters)
{
	using DetectBoard::EFrame;

	const FString TestDir = MakeTestDir(TEXT("DetectBoardFrames"));
	IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	TStrongObjectPtr<UFootageCaptureData> Capture(DetectBoard::MakeCapture(TestDir, {
		{ EFrame::Board, EFrame::Board },
		{ EFrame::Blank, EFrame::Blank },
		{ EFrame::Board, EFrame::Blank },
		{ EFrame::BlurredBoard, EFrame::BlurredBoard } }));
	if (!TestNotNull(TEXT("Chessboard capture"), Capture.Get()) || !Capture)
	{
		return false;
	}

	// Pinned for the whole run (the calls read them on the game thread when made); put back by the last command.
	const DetectBoard::FPinnedSettings Pinned;

	// Out of order and repeated on purpose: results come back once per frame, in frame order.
	DetectBoard::WaitFor(this, UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture.Get(), DetectBoard::Board(), { 3, 0, 1, 2, 0 }),
		[this](const UMetaHumanDetectBoardAsyncResult& InResult)
		{
			if (!TestEqual(TEXT("No error"), InResult.Error, FString()))
			{
				return;
			}

			const FMetaHumanDetectBoardResult& Value = InResult.Value;
			if (!TestEqual(TEXT("One entry per distinct frame"), Value.Frames.Num(), 4))
			{
				return;
			}
			for (int32 Index = 0; Index < 4; ++Index)
			{
				TestEqual(TEXT("Frames come back in frame order"), Value.Frames[Index].FrameIndex, Index);
			}

			const FMetaHumanCalibrationFrameDetection& Sharp = Value.Frames[0];
			TestTrue(TEXT("Sharp board: Detected"), Sharp.Status == EMetaHumanCalibrationBoardDetectionStatus::Detected);
			TestTrue(TEXT("Sharp board: found by both cameras"), Sharp.bFoundInCameraA && Sharp.bFoundInCameraB);
			TestEqual(TEXT("Sharp board: camera A has every inner corner"), Sharp.CornersCameraA.Num(), DetectBoard::InnerCorners);
			TestEqual(TEXT("Sharp board: camera B has every inner corner"), Sharp.CornersCameraB.Num(), DetectBoard::InnerCorners);
			TestTrue(FString::Printf(TEXT("Sharp board: edge blur %.2f%% is within the default 8%%"), Sharp.EdgeBlurPercentCameraA), Sharp.EdgeBlurPercentCameraA < 8.0f);

			FBox2D Bounds(ForceInit);
			for (const FVector2D& Corner : Sharp.CornersCameraA)
			{
				Bounds += Corner;
			}
			const double First = DetectBoard::Inset + DetectBoard::SquarePixels;
			TestTrue(FString::Printf(TEXT("Corners span the drawn inner corners (got %s)"), *Bounds.ToString()),
				Bounds.Min.Equals(FVector2D(First, First), 2.0)
				&& Bounds.Max.Equals(FVector2D(First + (DetectBoard::SquaresX - 2) * DetectBoard::SquarePixels, First + (DetectBoard::SquaresY - 2) * DetectBoard::SquarePixels), 2.0));

			const FMetaHumanCalibrationFrameDetection& Blank = Value.Frames[1];
			TestTrue(TEXT("Blank frame: NotFound"), Blank.Status == EMetaHumanCalibrationBoardDetectionStatus::NotFound);
			TestTrue(TEXT("Blank frame: found by neither camera, no corners, no blur"),
				!Blank.bFoundInCameraA && !Blank.bFoundInCameraB && Blank.CornersCameraA.IsEmpty() && Blank.CornersCameraB.IsEmpty() && Blank.EdgeBlurPercentCameraA == 0.0f);

			const FMetaHumanCalibrationFrameDetection& OneCamera = Value.Frames[2];
			TestTrue(TEXT("Board seen by camera A only: NotFound"), OneCamera.Status == EMetaHumanCalibrationBoardDetectionStatus::NotFound);
			TestTrue(TEXT("Board seen by camera A only: A found it, B did not"), OneCamera.bFoundInCameraA && !OneCamera.bFoundInCameraB);
			TestTrue(TEXT("Board seen by camera A only: A's corners are reported"), OneCamera.CornersCameraA.Num() == DetectBoard::InnerCorners && OneCamera.CornersCameraB.IsEmpty());

			const FMetaHumanCalibrationFrameDetection& Blurred = Value.Frames[3];
			TestTrue(TEXT("Blurred board: TooBlurry"), Blurred.Status == EMetaHumanCalibrationBoardDetectionStatus::TooBlurry);
			TestTrue(TEXT("Blurred board: found by both cameras"), Blurred.bFoundInCameraA && Blurred.bFoundInCameraB);
			TestTrue(FString::Printf(TEXT("Blurred board: edge blur %.2f%% exceeds the default 8%%"), Blurred.EdgeBlurPercentCameraA), Blurred.EdgeBlurPercentCameraA > 8.0f);

			TestEqual(TEXT("Only the sharp frame counts as Detected"), Value.DetectedFrameCount, 1);
			TestTrue(TEXT("Coverage grid is the Coverage Map setting"),
				Value.CoverageGridSize == FIntPoint(DetectBoard::PinnedCoverageMap.X, DetectBoard::PinnedCoverageMap.Y));
			TestEqual(TEXT("Camera A coverage counts the Detected frame's corners per cell"), Value.CoverageCameraA, DetectBoard::ExpectedCoverage);
			TestEqual(TEXT("Camera B coverage counts the Detected frame's corners per cell"), Value.CoverageCameraB, DetectBoard::ExpectedCoverage);
			TestEqual(TEXT("Covered cells need the Number Of Points Threshold setting"), Value.CoveredCellCornerCount, DetectBoard::PinnedNumberOfPointsThreshold);
			TestEqual(TEXT("Half the cells hold at least that many corners (camera A)"), Value.CoveredFractionCameraA, 0.5f);
			TestEqual(TEXT("Half the cells hold at least that many corners (camera B)"), Value.CoveredFractionCameraB, 0.5f);
		});

	// The same blurred frame passes once enough edge blur is allowed.
	DetectBoard::WaitFor(this, UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture.Get(), DetectBoard::Board(), { 3 }, 100.0f),
		[this](const UMetaHumanDetectBoardAsyncResult& InResult)
		{
			TestTrue(TEXT("Blurred board is Detected with MaximumEdgeBlurPercent 100"),
				InResult.Error.IsEmpty() && InResult.Value.Frames.Num() == 1 && InResult.Value.Frames[0].Status == EMetaHumanCalibrationBoardDetectionStatus::Detected);
		});

	// Canceling straight away settles with [Canceled] and nothing else.
	UMetaHumanDetectBoardAsyncResult* Canceled = UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture.Get(), DetectBoard::Board(), { 0, 1, 2, 3 });
	Canceled->Cancel();
	DetectBoard::WaitFor(this, Canceled, [this](const UMetaHumanDetectBoardAsyncResult& InResult)
	{
		TestTrue(FString::Printf(TEXT("Canceled run reports [Canceled] (got '%s')"), *InResult.Error), ErrorHasLabel(InResult.Error, ErrorLabel::Canceled));
		TestTrue(TEXT("Canceled run carries no frames"), InResult.Value.Frames.IsEmpty());
	});

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([TestDir, Capture, Pinned]()
	{
		Pinned.Restore();
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_DetectBoardUnreadableFrame,
	"MetaHuman.Calibration.Scripting.Generator.DetectCalibrationBoard.UnreadableFrame", TestFlags)

bool FCalibrationGeneration_DetectBoardUnreadableFrame::RunTest(const FString& Parameters)
{
	using DetectBoard::EFrame;

	const FString TestDir = MakeTestDir(TEXT("DetectBoardUnreadableFrame"));
	IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	TStrongObjectPtr<UFootageCaptureData> Capture(DetectBoard::MakeCapture(TestDir, { { EFrame::Board, EFrame::Board }, { EFrame::Board, EFrame::Board } }));
	if (!TestNotNull(TEXT("Chessboard capture"), Capture.Get()) || !Capture)
	{
		return false;
	}

	// Frame 0 stays readable, so the capture itself still validates; only frame 1's image for camera B is broken.
	TestTrue(TEXT("Corrupt camera B's frame 1"), FFileHelper::SaveStringToFile(TEXT("not an image"), *(TestDir / TEXT("CameraB") / TEXT("frame_0001.png"))));

	const DetectBoard::FPinnedSettings Pinned;
	AddExpectedMessagePlain(TEXT("[InvalidCaptureData] The image of frame 1 could not be read for camera B"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	DetectBoard::WaitFor(this, UMetaHumanCalibrationGenerator::DetectCalibrationBoard(Capture.Get(), DetectBoard::Board(), { 0, 1 }),
		[this](const UMetaHumanDetectBoardAsyncResult& InResult)
		{
			TestTrue(FString::Printf(TEXT("Unreadable image fails with [InvalidCaptureData] naming the frame and camera (got '%s')"), *InResult.Error),
				ErrorHasLabel(InResult.Error, ErrorLabel::InvalidCaptureData) && InResult.Error.Contains(TEXT("The image of frame 1 could not be read for camera B")));
			TestTrue(TEXT("No frames are returned"), InResult.Value.Frames.IsEmpty());
		});

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([TestDir, Capture, Pinned]()
	{
		Pinned.Restore();
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_PatternDetectorDiagnosis,
	"MetaHuman.Calibration.Scripting.Generator.PatternDetector.Diagnosis", TestFlags)

bool FCalibrationGeneration_PatternDetectorDiagnosis::RunTest(const FString& Parameters)
{
	using DetectBoard::EFrame;
	using FDetector = FMetaHumanCalibrationPatternDetector;

	const FString TestDir = MakeTestDir(TEXT("PatternDetectorDiagnosis"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	};
	IFileManager::Get().MakeDirectory(*TestDir, true);
	const FString Sharp = TestDir / TEXT("Sharp.png");
	const FString Blurred = TestDir / TEXT("Blurred.png");
	if (!TestTrue(TEXT("Draw the frames"), DetectBoard::WriteFrame(Sharp, EFrame::Board) && DetectBoard::WriteFrame(Blurred, EFrame::BlurredBoard)))
	{
		return false;
	}

	const FIntVector2 Size(DetectBoard::ImageWidth, DetectBoard::ImageHeight);
	TUniquePtr<FDetector> Detector = FDetector::CreateFromNew(
		{ .Width = DetectBoard::SquaresX - 1, .Height = DetectBoard::SquaresY - 1, .SquareSize = 1.0f }, { { TEXT("A"), Size }, { TEXT("B"), Size } }, 1.0f);
	if (!TestNotNull(TEXT("Detector"), Detector.Get()) || !Detector)
	{
		return false;
	}

	const TPair<FString, FString> Cameras(TEXT("A"), TEXT("B"));
	const FDetector::FSharpnessCriterion Default = { .MaximumEdgeBlurRatio = 0.08f };
	const FDetector::FSharpnessCriterion Lenient = { .MaximumEdgeBlurRatio = 1.0f };

	TestTrue(TEXT("DetectPattern finds the sharp board"), Detector->DetectPattern(Cameras, { Sharp, Sharp }, Default).IsSet());

	// A found but blurred board: the diagnosis keeps the corners and the measured blur, DetectPattern still rejects it.
	const FDetector::FFrameDiagnosis Diagnosis = Detector->DiagnosePattern(Cameras, { Blurred, Blurred }, Default);
	TestTrue(TEXT("Blurred board is TooBlurry"), Diagnosis.Outcome == FDetector::EOutcome::TooBlurry);
	TestTrue(TEXT("Both cameras found it, with every corner"), Diagnosis.First.bFound && Diagnosis.Second.bFound
		&& Diagnosis.First.Corners.Num() == DetectBoard::InnerCorners && Diagnosis.Second.Corners.Num() == DetectBoard::InnerCorners);
	TestTrue(TEXT("Its measured blur exceeds the limit"), Diagnosis.First.EdgeBlurRatio.Get(0.0) > Default.MaximumEdgeBlurRatio);
	TestFalse(TEXT("DetectPattern returns nothing for it"), Detector->DetectPattern(Cameras, { Blurred, Blurred }, Default).IsSet());
	TestTrue(TEXT("DetectPattern returns it once the limit allows"), Detector->DetectPattern(Cameras, { Blurred, Blurred }, Lenient).IsSet());

	const FDetector::FFrameDiagnosis Missing = Detector->DiagnosePattern(Cameras, { TestDir / TEXT("Missing.png"), Sharp }, Default);
	TestTrue(TEXT("A missing image is unreadable for camera A"), Missing.Outcome == FDetector::EOutcome::ImageUnreadable && !Missing.First.bImageReadable);
	return true;
}

// ============================================================
// Board config files and settings (sync; errors are raised)
// ============================================================

// RaiseScriptError only reports from inside a script frame, which a direct C++ call doesn't have.
static FString CaptureScriptErrors(TFunction<void()>&& InCall)
{
	FScopedScriptExceptionCapture Capture;
	FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(InCall));
	return Capture.GetCapturedMessage();
}

static void CopyConfigProperties(const UObject& InFrom, UObject& InTo)
{
	for (TFieldIterator<FProperty> It(InFrom.GetClass()); It; ++It)
	{
		if (It->HasAnyPropertyFlags(CPF_Config))
		{
			It->CopyCompleteValue_InContainer(&InTo, &InFrom);
		}
	}
}

/** The settings as last saved, read from config into a new object; the live settings object is left alone. */
static TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> LoadSavedCalibrationSettings()
{
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> Saved(NewObject<UMetaHumanCalibrationGeneratorSettings>(GetTransientPackage()));
	Saved->LoadConfig();
	return Saved;
}

/**
 * Keeps the settings both as saved and as currently in memory, and puts both back when it goes out of scope: the saved
 * values are saved again, then the in-memory values are restored without saving. A test can then change and save the
 * settings without losing, or saving, edits the person running it had not saved.
 */
class FCalibrationSettingsSnapshot
{
public:

	explicit FCalibrationSettingsSnapshot(UMetaHumanCalibrationGeneratorSettings& InSettings)
		: Settings(InSettings)
		, Saved(LoadSavedCalibrationSettings())
		, InMemory(NewObject<UMetaHumanCalibrationGeneratorSettings>(GetTransientPackage()))
	{
		CopyConfigProperties(Settings, *InMemory);
	}

	~FCalibrationSettingsSnapshot()
	{
		CopyConfigProperties(*Saved, Settings);
		Settings.SaveConfig();
		CopyConfigProperties(*InMemory, Settings);
	}

	FCalibrationSettingsSnapshot(const FCalibrationSettingsSnapshot&) = delete;
	FCalibrationSettingsSnapshot& operator=(const FCalibrationSettingsSnapshot&) = delete;

private:

	UMetaHumanCalibrationGeneratorSettings& Settings;
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> Saved;
	TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> InMemory;
};

static FString MakeBoardConfigTestDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("CalibrationBoardConfig"), FGuid::NewGuid().ToString()));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_BoardConfigFileRoundTrip,
	"MetaHuman.Calibration.Scripting.Generator.BoardConfigFile.RoundTrip", TestFlags)

bool FCalibrationGeneration_BoardConfigFileRoundTrip::RunTest(const FString& Parameters)
{
	using namespace UE::MetaHuman::CalibrationGeneration;

	const FString Dir = MakeBoardConfigTestDir();
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir, false, true); };

	FMetaHumanCalibrationBoardConfig Board;
	Board.BoardPatternWidth = 9;
	Board.BoardPatternHeight = 14;
	Board.BoardSquareSizeCm = 1.5f;

	// The folder doesn't exist yet: saving creates it.
	const FString File = FPaths::Combine(Dir, TEXT("Nested"), TEXT("Board.json"));
	TestEqual(TEXT("Save raises nothing"), CaptureScriptErrors([&Board, &File]() { UMetaHumanCalibrationGenerator::SaveBoardConfig(Board, File); }), FString());

	// The writer lower-cases the first letter of each key; LoadBoardConfig looks the fields up by their C++ names, and
	// FJsonObject field lookup ignores case, so the file still loads.
	// The file is UTF-16LE without a byte order mark (see WriteBoardConfigFile), so decode it as such to read the raw keys.
	TArray<uint8> SavedBytes;
	TestTrue(TEXT("Read the saved file"), FFileHelper::LoadFileToArray(SavedBytes, *File));
	const auto SavedChars = StringCast<TCHAR>(reinterpret_cast<const UTF16CHAR*>(SavedBytes.GetData()), SavedBytes.Num() / 2);
	const FString SavedText = FString::ConstructFromPtrSize(SavedChars.Get(), SavedChars.Length());
	TestTrue(TEXT("Saved keys are lower camel case"), SavedText.Contains(TEXT("\"boardPatternWidth\""), ESearchCase::CaseSensitive));

	FMetaHumanCalibrationBoardConfig Loaded;
	TestEqual(TEXT("Load raises nothing"), CaptureScriptErrors([&Loaded, &File]() { Loaded = UMetaHumanCalibrationGenerator::LoadBoardConfig(File); }), FString());
	TestEqual(TEXT("Width round-trips"), Loaded.BoardPatternWidth, 9);
	TestEqual(TEXT("Height round-trips"), Loaded.BoardPatternHeight, 14);
	TestEqual(TEXT("Square size round-trips"), Loaded.BoardSquareSizeCm, 1.5f);

	// The editor's Config > Open Config reads the same file.
	const TSharedPtr<FJsonObject> Json = ReadBoardConfigFile(File);
	const UMetaHumanCalibrationGeneratorConfig* EditorConfig = Json ? BoardConfigFromJson(Json.ToSharedRef()) : nullptr;
	TestNotNull(TEXT("Open Config reads the saved file"), EditorConfig);
	if (EditorConfig)
	{
		TestEqual(TEXT("Open Config width"), EditorConfig->BoardPatternWidth, 9);
		TestEqual(TEXT("Open Config height"), EditorConfig->BoardPatternHeight, 14);
		TestEqual(TEXT("Open Config square size"), EditorConfig->BoardSquareSize, 1.5f);
	}

	// And a file the editor's Config > Save Config wrote loads from script.
	const FString EditorFile = FPaths::Combine(Dir, TEXT("EditorBoard.json"));
	UMetaHumanCalibrationGeneratorConfig* EditorSaved = NewObject<UMetaHumanCalibrationGeneratorConfig>();
	EditorSaved->BoardPatternWidth = 7;
	EditorSaved->BoardPatternHeight = 10;
	EditorSaved->BoardSquareSize = 2.0f;
	TestTrue(TEXT("Save Config writes the file"), WriteBoardConfigFile(*EditorSaved, EditorFile));

	TestEqual(TEXT("Load of an editor file raises nothing"), CaptureScriptErrors([&Loaded, &EditorFile]() { Loaded = UMetaHumanCalibrationGenerator::LoadBoardConfig(EditorFile); }), FString());
	TestEqual(TEXT("Editor file width"), Loaded.BoardPatternWidth, 7);
	TestEqual(TEXT("Editor file height"), Loaded.BoardPatternHeight, 10);
	TestEqual(TEXT("Editor file square size"), Loaded.BoardSquareSizeCm, 2.0f);

	// A script or a text editor usually writes UTF-8; the editor writes UTF-16. Both load.
	const FString Utf8File = FPaths::Combine(Dir, TEXT("Utf8Board.json"));
	TestTrue(TEXT("Write a UTF-8 file"), FFileHelper::SaveStringToFile(TEXT("{\"boardPatternWidth\": 5, \"boardPatternHeight\": 8, \"boardSquareSize\": 3.0}"),
		*Utf8File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));

	TestEqual(TEXT("Load of a UTF-8 file raises nothing"), CaptureScriptErrors([&Loaded, &Utf8File]() { Loaded = UMetaHumanCalibrationGenerator::LoadBoardConfig(Utf8File); }), FString());
	TestEqual(TEXT("UTF-8 file width"), Loaded.BoardPatternWidth, 5);
	TestEqual(TEXT("UTF-8 file height"), Loaded.BoardPatternHeight, 8);
	TestEqual(TEXT("UTF-8 file square size"), Loaded.BoardSquareSizeCm, 3.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_BoardConfigFileRejects,
	"MetaHuman.Calibration.Scripting.Generator.BoardConfigFile.Rejects", TestFlags)

bool FCalibrationGeneration_BoardConfigFileRejects::RunTest(const FString& Parameters)
{
	const FString Dir = MakeBoardConfigTestDir();
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir, false, true); };

	// Expected log messages are shared by the whole test and a message is matched by the first expectation it fits, so each
	// distinct message is expected once, by text no other message contains.
	TSet<FString> RegisteredMessages;
	auto ExpectRaise = [this, &RegisteredMessages](const TCHAR* InWhat, const TCHAR* InLabel, const FString& InMessage, TFunction<void()>&& InCall)
	{
		if (!RegisteredMessages.Contains(InMessage))
		{
			RegisteredMessages.Add(InMessage);
			AddExpectedMessagePlain(InMessage, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
		}

		const FString Raised = CaptureScriptErrors(MoveTemp(InCall));
		const FString Label = FString::Printf(TEXT("[%s]"), InLabel);
		TestTrue(FString::Printf(TEXT("%s: '%s' starts with '%s' and contains '%s'"), InWhat, *Raised, *Label, *InMessage),
			Raised.StartsWith(Label) && Raised.Contains(InMessage));
	};

	FMetaHumanCalibrationBoardConfig SquareBoard;
	SquareBoard.BoardPatternWidth = 10;
	SquareBoard.BoardPatternHeight = 10;

	const FString InvalidBoardFile = FPaths::Combine(Dir, TEXT("Square.json"));
	ExpectRaise(TEXT("Save of a symmetrical board"), TEXT("InvalidBoardConfig"), TEXT("BoardConfig is symmetrical"),
		[&SquareBoard, &InvalidBoardFile]() { UMetaHumanCalibrationGenerator::SaveBoardConfig(SquareBoard, InvalidBoardFile); });
	TestFalse(TEXT("Nothing is written for an invalid board"), FPaths::FileExists(InvalidBoardFile));

	ExpectRaise(TEXT("Save to a relative path"), TEXT("InvalidFilePath"), TEXT("must be an absolute file path"),
		[]() { UMetaHumanCalibrationGenerator::SaveBoardConfig(FMetaHumanCalibrationBoardConfig(), TEXT("Relative/Board.json")); });
	ExpectRaise(TEXT("Save to an empty path"), TEXT("InvalidFilePath"), TEXT("must be an absolute file path"),
		[]() { UMetaHumanCalibrationGenerator::SaveBoardConfig(FMetaHumanCalibrationBoardConfig(), FString()); });
	ExpectRaise(TEXT("Save to a drive-relative path"), TEXT("InvalidFilePath"), TEXT("must be an absolute file path"),
		[]() { UMetaHumanCalibrationGenerator::SaveBoardConfig(FMetaHumanCalibrationBoardConfig(), TEXT("C:Board.json")); });

	ExpectRaise(TEXT("Load from a relative path"), TEXT("InvalidFilePath"), TEXT("must be an absolute file path"),
		[]() { UMetaHumanCalibrationGenerator::LoadBoardConfig(TEXT("Relative/Board.json")); });
	ExpectRaise(TEXT("Load from a drive-relative path"), TEXT("InvalidFilePath"), TEXT("must be an absolute file path"),
		[]() { UMetaHumanCalibrationGenerator::LoadBoardConfig(TEXT("C:Board.json")); });
	ExpectRaise(TEXT("Load of a missing file"), TEXT("InvalidFilePath"), TEXT("No file exists at"),
		[&Dir]() { UMetaHumanCalibrationGenerator::LoadBoardConfig(FPaths::Combine(Dir, TEXT("Missing.json"))); });

	// Written as UTF-8, as a script or a text editor would.
	auto LoadText = [this, &Dir](const TCHAR* InName, const TCHAR* InText)
	{
		const FString File = FPaths::Combine(Dir, InName);
		TestTrue(FString::Printf(TEXT("Write %s"), InName), FFileHelper::SaveStringToFile(InText, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		return [File]() { UMetaHumanCalibrationGenerator::LoadBoardConfig(File); };
	};

	ExpectRaise(TEXT("Load of a file that is not JSON"), TEXT("FileError"), TEXT("is not a JSON board config"),
		LoadText(TEXT("NotJson.json"), TEXT("not json")));
	ExpectRaise(TEXT("Load of a file without a square size"), TEXT("FileError"), TEXT("no numeric 'boardSquareSize' field"),
		LoadText(TEXT("NoSquareSize.json"), TEXT("{\"boardPatternWidth\": 11, \"boardPatternHeight\": 16}")));
	ExpectRaise(TEXT("Load of a file with a text width"), TEXT("FileError"), TEXT("no numeric 'boardPatternWidth' field"),
		LoadText(TEXT("TextWidth.json"), TEXT("{\"boardPatternWidth\": \"11\", \"boardPatternHeight\": 16, \"boardSquareSize\": 0.75}")));
	ExpectRaise(TEXT("Load of a file with a fractional width"), TEXT("FileError"), TEXT("'boardPatternWidth' must be a whole number"),
		LoadText(TEXT("FractionalWidth.json"), TEXT("{\"boardPatternWidth\": 9.7, \"boardPatternHeight\": 16, \"boardSquareSize\": 0.75}")));
	ExpectRaise(TEXT("Load of a symmetrical board"), TEXT("InvalidBoardConfig"), TEXT("BoardConfig is symmetrical"),
		LoadText(TEXT("SquareBoard.json"), TEXT("{\"boardPatternWidth\": 10, \"boardPatternHeight\": 10, \"boardSquareSize\": 0.75}")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_SaveSettings,
	"MetaHuman.Calibration.Scripting.Generator.Settings.SaveSettings", TestFlags)

bool FCalibrationGeneration_SaveSettings::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrationGeneratorSettings* Settings = UMetaHumanCalibrationGeneratorSettings::GetMetaHumanCalibrationGeneratorSettings();
	if (!TestNotNull(TEXT("The getter returns a settings object"), Settings) || !Settings
		|| !TestTrue(TEXT("The getter returns the default settings object"), Settings == GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>()))
	{
		return false;
	}

	// Saving needs the Project Settings tab; where the editor hides it (UEFN) only the refusal can be tested, and that is
	// covered below by hiding the tab.
	if (!FGlobalTabmanager::Get()->GetTabPermissionList()->PassesFilter(FName(TEXT("ProjectSettings"))))
	{
		AddInfo(TEXT("Skipped: this editor hides Project Settings, so SaveSettings refuses by design."));
		return true;
	}

	// Edits are made directly on the settings object, as set_editor_property does from Python. The snapshot puts back both
	// the saved and the in-memory settings, so edits the person running the test hadn't saved stay unsaved.
	const FCalibrationSettingsSnapshot Snapshot(*Settings);

	const int32 SavedTargetNumberOfFrames = LoadSavedCalibrationSettings()->TargetNumberOfFrames == 7 ? 8 : 7;
	Settings->TargetNumberOfFrames = SavedTargetNumberOfFrames;
	TestEqual(TEXT("Save raises nothing"), CaptureScriptErrors([Settings]() { Settings->SaveSettings(); }), FString());

	// Reloading from config discards in-memory edits, so only what was saved comes back.
	Settings->TargetNumberOfFrames = 99;
	Settings->ReloadConfig();
	TestEqual(TEXT("Target Number of Frames is saved"), Settings->TargetNumberOfFrames, SavedTargetNumberOfFrames);

	auto ExpectRaise = [this, Settings](const FString& InExpected)
	{
		AddExpectedMessagePlain(InExpected, ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FString Raised = CaptureScriptErrors([Settings]() { Settings->SaveSettings(); });
		TestTrue(FString::Printf(TEXT("'%s' contains '%s'"), *Raised, *InExpected), Raised.Contains(InExpected));

		Settings->ReloadConfig();
	};

	Settings->TargetNumberOfFrames = 0;
	ExpectRaise(TEXT("must be at least 1, not 0"));
	TestEqual(TEXT("Nothing is saved when a value is out of range"), Settings->TargetNumberOfFrames, SavedTargetNumberOfFrames);

	Settings->CoverageMap = FIntVector2(8, 65);
	ExpectRaise(TEXT("Coverage Map Y must be 1 to 64, not 65"));

	Settings->ScaleFactor = 2.0f;
	ExpectRaise(TEXT("Scale Factor must be 0.1 to 1.0, not 2"));

	// NaN fails every comparison; it must still be rejected rather than saved.
	Settings->ScaleFactor = std::numeric_limits<float>::quiet_NaN();
	const FNumericProperty* ScaleFactorProperty = CastField<FNumericProperty>(
		UMetaHumanCalibrationGeneratorSettings::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UMetaHumanCalibrationGeneratorSettings, ScaleFactor)));
	const FString NaNText = ScaleFactorProperty ? ScaleFactorProperty->GetNumericPropertyValueToString(&Settings->ScaleFactor) : FString();
	ExpectRaise(FString::Printf(TEXT("Scale Factor must be 0.1 to 1.0, not %s"), *NaNText));
	TestTrue(TEXT("Nothing is saved for a NaN Scale Factor"), FMath::IsFinite(Settings->ScaleFactor));

	{
		const FName Owner(TEXT("MetaHumanCalibrationGenerationTest"));
		TSharedRef<FNamePermissionList>& TabPermissions = FGlobalTabmanager::Get()->GetTabPermissionList();
		TabPermissions->AddDenyListItem(Owner, FName(TEXT("ProjectSettings")));
		ON_SCOPE_EXIT
		{
			TabPermissions->UnregisterOwner(Owner);
		};

		Settings->TargetNumberOfFrames = SavedTargetNumberOfFrames + 1;
		ExpectRaise(TEXT("Project Settings aren't available"));
		TestEqual(TEXT("Nothing is saved where Project Settings are hidden"), Settings->TargetNumberOfFrames, SavedTargetNumberOfFrames);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_SettingsSnapshot,
	"MetaHuman.Calibration.Scripting.Generator.Settings.TestSnapshotKeepsUnsavedEdits", TestFlags)

bool FCalibrationGeneration_SettingsSnapshot::RunTest(const FString& Parameters)
{
	UMetaHumanCalibrationGeneratorSettings* Settings = GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>();
	const FCalibrationSettingsSnapshot Outer(*Settings);

	const TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> SavedBefore = LoadSavedCalibrationSettings();
	const int32 UnsavedMinimumPointsPerBlock = SavedBefore->MinimumPointsPerBlock + 1;

	// An edit made before the test runs and never saved, then a test that changes and saves other settings.
	Settings->MinimumPointsPerBlock = UnsavedMinimumPointsPerBlock;
	{
		const FCalibrationSettingsSnapshot Snapshot(*Settings);
		Settings->TargetNumberOfFrames = SavedBefore->TargetNumberOfFrames == 7 ? 8 : 7;
		Settings->SaveSettings();
	}

	const TStrongObjectPtr<UMetaHumanCalibrationGeneratorSettings> SavedAfter = LoadSavedCalibrationSettings();
	TestEqual(TEXT("The unsaved edit is still in memory"), Settings->MinimumPointsPerBlock, UnsavedMinimumPointsPerBlock);
	TestEqual(TEXT("The unsaved edit was not saved"), SavedAfter->MinimumPointsPerBlock, SavedBefore->MinimumPointsPerBlock);
	TestEqual(TEXT("The test's saved change was undone"), SavedAfter->TargetNumberOfFrames, SavedBefore->TargetNumberOfFrames);
	return true;
}

// ============================================================
// Reflected API contract
// ============================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCalibrationGeneration_ApiContract,
	"MetaHuman.Calibration.Scripting.Generator.ApiContract", TestFlags)

bool FCalibrationGeneration_ApiContract::RunTest(const FString& Parameters)
{
	auto CheckEntryPoint = [this](const UClass* InClass, const TCHAR* InFunctionName)
	{
		TestTrue(FString::Printf(TEXT("%s is a toolset provider"), *InClass->GetName()), InClass->ImplementsInterface(UToolsetProvider::StaticClass()));

		const UFunction* Function = InClass->FindFunctionByName(InFunctionName);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), InFunctionName), Function))
		{
			return;
		}

		TestFalse(FString::Printf(TEXT("%s is not BlueprintCallable"), InFunctionName), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		TestTrue(FString::Printf(TEXT("%s is static"), InFunctionName), Function->HasAnyFunctionFlags(FUNC_Static));
#if WITH_EDITORONLY_DATA
		TestTrue(FString::Printf(TEXT("%s is PythonCallable"), InFunctionName), Function->HasMetaData(TEXT("PythonCallable")));
		TestTrue(FString::Printf(TEXT("%s is AICallable"), InFunctionName), Function->HasMetaData(TEXT("AICallable")));
#endif
	};

	auto CheckStillBlueprintCallable = [this](const UClass* InClass, std::initializer_list<const TCHAR*> InFunctionNames)
	{
		for (const TCHAR* FunctionName : InFunctionNames)
		{
			const UFunction* Function = InClass->FindFunctionByName(FunctionName);
			TestTrue(FString::Printf(TEXT("%s::%s is still BlueprintCallable"), *InClass->GetName(), FunctionName), Function && Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
	};

	CheckEntryPoint(UMetaHumanCalibrationGenerator::StaticClass(), TEXT("GenerateCalibration"));
	CheckEntryPoint(UMetaHumanCalibrationGenerator::StaticClass(), TEXT("DetectCalibrationBoard"));
	CheckEntryPoint(UMetaHumanCalibrationGenerator::StaticClass(), TEXT("SaveBoardConfig"));
	CheckEntryPoint(UMetaHumanCalibrationGenerator::StaticClass(), TEXT("LoadBoardConfig"));
	CheckEntryPoint(UMetaHumanCalibrationAutoFrameSelector::StaticClass(), TEXT("ProposeCalibrationFrames"));

	for (const UClass* ResultClass : { UMetaHumanCalibrateAsyncResult::StaticClass(), UMetaHumanProposeFramesAsyncResult::StaticClass(), UMetaHumanDetectBoardAsyncResult::StaticClass() })
	{
		TestTrue(FString::Printf(TEXT("%s derives from UCaptureCancellableAsyncResult"), *ResultClass->GetName()), ResultClass->IsChildOf(UCaptureCancellableAsyncResult::StaticClass()));
		for (const TCHAR* FunctionName : { TEXT("Cancel"), TEXT("GetProgress") })
		{
			const UFunction* Function = ResultClass->FindFunctionByName(FunctionName);
#if WITH_EDITORONLY_DATA
			TestTrue(FString::Printf(TEXT("%s::%s is PythonCallable"), *ResultClass->GetName(), FunctionName), Function && Function->HasMetaData(TEXT("PythonCallable")));
#else
			TestNotNull(FString::Printf(TEXT("%s::%s exists"), *ResultClass->GetName(), FunctionName), Function);
#endif
		}
	}

	for (const TCHAR* FunctionName : { TEXT("GetMetaHumanCalibrationGeneratorSettings"), TEXT("SaveSettings") })
	{
		const UFunction* Function = UMetaHumanCalibrationGeneratorSettings::StaticClass()->FindFunctionByName(FunctionName);
		if (TestNotNull(FString::Printf(TEXT("Settings %s exists"), FunctionName), Function))
		{
			TestFalse(FString::Printf(TEXT("Settings %s is not BlueprintCallable"), FunctionName), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
#if WITH_EDITORONLY_DATA
			TestTrue(FString::Printf(TEXT("Settings %s is PythonCallable"), FunctionName), Function->HasMetaData(TEXT("PythonCallable")));
#endif
		}
	}

	// A GenerateCalibration params object can also be passed to ProposeCalibrationFrames (Python accepts a derived struct).
	TestTrue(TEXT("Generate params extend the frame selection params"),
		FMetaHumanCalibrationGenerateParams::StaticStruct()->IsChildOf(FMetaHumanCalibrationFrameSelectionParams::StaticStruct()));

	CheckStillBlueprintCallable(UMetaHumanCalibrationGenerator::StaticClass(),
		{ TEXT("Init"), TEXT("ConfigureCameras"), TEXT("Process"), TEXT("GetLastRMSError"), TEXT("GetLastError"), TEXT("GetLastErrorStruct"), TEXT("ExportCalibration") });
	CheckStillBlueprintCallable(UMetaHumanCalibrationAutoFrameSelector::StaticClass(), { TEXT("Run") });
	return true;
}

} // namespace UE::MetaHuman::CalibrationGeneration::Tests

#endif // WITH_AUTOMATION_TESTS