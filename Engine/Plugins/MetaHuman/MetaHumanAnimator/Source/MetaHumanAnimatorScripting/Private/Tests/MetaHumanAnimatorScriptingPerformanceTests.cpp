// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingSubsystem.h"
#include "MetaHumanAnimatorScriptingPerformanceAsyncResult.h"

#include "Animation/Skeleton.h"
#include "CaptureData.h"
#include "Editor.h"
#include "Sound/SoundWave.h"
#include "FrameAnimationData.h"
#include "IAssetTools.h"
#include "Misc/ScopeExit.h"
#include "MetaHumanPerformance.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Pipeline/PipelineData.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils
{

static constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

static UMetaHumanAnimatorScriptingSubsystem* GetSubsystem()
{
	return GEditor ? GEditor->GetEditorSubsystem<UMetaHumanAnimatorScriptingSubsystem>() : nullptr;
}

/** Whether an asynchronous function rejected its arguments on its result: completed at once, with the error. */
static bool TestRejected(FAutomationTestBase& InTest, const TCHAR* InWhat, const UAsyncFunctionResult* InResult, const TCHAR* InError)
{
	const bool bRejected = InResult && InResult->bIsComplete && InResult->Error.Contains(InError);
	if (!bRejected)
	{
		InTest.AddError(FString::Printf(TEXT("%s: expected a completed result with error '%s', got '%s'."), InWhat, InError, InResult ? *InResult->Error : TEXT("null")));
	}
	return bRejected;
}
/**
 * A transient Performance with solved data on frames 0 and 2 (head pose and the curves CTRL_A and CTRL_B) and an
 * unprocessed frame 1, as a solve leaves it.
 */
static UMetaHumanPerformance* MakeSolvedPerformance()
{
	UMetaHumanPerformance* Performance = NewObject<UMetaHumanPerformance>(GetTransientPackage(), NAME_None, RF_Transient);
	Performance->AnimationData.AddDefaulted(3);
	for (const int32 Frame : { 0, 2 })
	{
		FFrameAnimationData& FrameData = Performance->AnimationData[Frame];
		FrameData.Pose = FTransform(FRotator(0.0, 10.0 * Frame, 0.0).Quaternion(), FVector(1.0 + Frame, 2.0, 3.0));
		FrameData.AnimationData.Add(TEXT("CTRL_B"), 0.5f);
		FrameData.AnimationData.Add(TEXT("CTRL_A"), 0.25f);
	}
	return Performance;
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_PipelineExitStatus,
	"MetaHuman.Performance.Scripting.PipelineExitStatus",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_PipelineExitStatus::RunTest(const FString& InParameters)
{
	using UE::MetaHuman::Pipeline::EPipelineExitStatus;

	// How a finished pipeline is reported when processing was not canceled through the result.
	auto Finish = [](EPipelineExitStatus InExitStatus)
	{
		UMetaHumanPerformanceProcessingAsyncResult* Result = NewObject<UMetaHumanPerformanceProcessingAsyncResult>();
		TSharedPtr<UE::MetaHuman::Pipeline::FPipelineData> PipelineData = MakeShared<UE::MetaHuman::Pipeline::FPipelineData>();
		PipelineData->SetExitStatus(InExitStatus);
		PipelineData->SetErrorNodeName(TEXT("TongueSolver"));
		PipelineData->SetErrorNodeCode(2);
		Result->HandleProcessingFinished(PipelineData);
		return Result->Error;
	};

	const FString StartError = Finish(EPipelineExitStatus::StartError);
	TestTrue(TEXT("A node that fails to start is a start failure"), StartError.StartsWith(TEXT("[PipelineStartFailed]")));
	TestTrue(TEXT("It names the node and its code"), StartError.Contains(TEXT("Node=TongueSolver; Code=2")));
	TestTrue(TEXT("A canceled pipeline is canceled"), Finish(EPipelineExitStatus::Aborted).StartsWith(TEXT("[PipelineAborted]")));
	TestTrue(TEXT("A pipeline that failed while processing has failed"), Finish(EPipelineExitStatus::ProcessError).StartsWith(TEXT("[PipelineFailed]")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_Rejects,
	"MetaHuman.Performance.Scripting.Rejects",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_Rejects::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// Without a script frame the errors are logged; Python gets them as exceptions.
	AddExpectedError(TEXT("[InvalidArgument:Performance] Performance is null."), EAutomationExpectedErrorFlags::Contains, 6, false);
	TestFalse(TEXT("Readiness of null"), Subsystem->GetProcessingReadiness(nullptr).bCanProcess);
	TestTrue(TEXT("Head poses of null"), Subsystem->GetHeadPoses(nullptr, 0, -1).IsEmpty());
	TestFalse(TEXT("Export capabilities of null"), Subsystem->GetExportCapabilities(nullptr).bCanExportFaceAnimation);
	TestTrue(TEXT("Curve names of null"), Subsystem->GetAnimationCurveNames(nullptr).IsEmpty());
	TestTrue(TEXT("Missing curves of null"), Subsystem->GetCurvesMissingFromSkeleton(nullptr, NewObject<USkeleton>()).IsEmpty());
	TestTrue(TEXT("Head poses of null, with a bad range"), Subsystem->GetHeadPoses(nullptr, -5, 1).IsEmpty());

	UMetaHumanPerformance* Performance = MakeSolvedPerformance();

	AddExpectedError(TEXT("[InvalidArgument:StartFrame] StartFrame -1 is outside the animation, which has 3 frames"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("Negative start"), Subsystem->GetHeadPoses(Performance, -1, -1).IsEmpty());
	AddExpectedError(TEXT("[InvalidArgument:StartFrame] StartFrame 4 is outside the animation"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("Start past the end"), Subsystem->GetHeadPoses(Performance, 4, -1).IsEmpty());
	AddExpectedError(TEXT("[InvalidArgument:EndFrame] EndFrame 1 must be from StartFrame (2)"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("End before start"), Subsystem->GetHeadPoses(Performance, 2, 1).IsEmpty());
	AddExpectedError(TEXT("[InvalidArgument:EndFrame] EndFrame 4 must be from StartFrame (0) to the frame count (3)"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("End past the end"), Subsystem->GetHeadPoses(Performance, 0, 4).IsEmpty());

	AddExpectedError(TEXT("[InvalidArgument:TargetSkeletonOrSkeletalMesh] TargetSkeletonOrSkeletalMesh is null."), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("Null skeleton"), Subsystem->GetCurvesMissingFromSkeleton(Performance, nullptr).IsEmpty());
	AddExpectedError(TEXT("is a MetaHumanPerformance. Pass a Skeleton or a Skeletal Mesh."), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("Not a skeleton"), Subsystem->GetCurvesMissingFromSkeleton(Performance, Performance).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_ProcessingRejects,
	"MetaHuman.Performance.Scripting.ProcessingRejects",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_ProcessingRejects::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// Inspection reports its failure in the payload; the verbs reject on their result. Nothing is created or processed.
	TestEqual(TEXT("Inspecting no footage"), Subsystem->InspectFootageForPerformance(nullptr).ErrorCode, EMetaHumanPerformanceErrorCode::InvalidInput);
	UFootageCaptureData* EmptyFootage = NewObject<UFootageCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	const FMetaHumanPerformanceFootageInspection Inspection = Subsystem->InspectFootageForPerformance(EmptyFootage);
	TestTrue(TEXT("Empty footage has no views"), Inspection.Views.IsEmpty() && Inspection.ErrorCode == EMetaHumanPerformanceErrorCode::None);

	TestRejected(*this, TEXT("No footage"), Subsystem->GenerateAnimationFromFootage(nullptr, FMetaHumanPerformanceParams(), FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidInput]"));
	TestRejected(*this, TEXT("No input type"), Subsystem->GenerateAnimationFromFootage(EmptyFootage, FMetaHumanPerformanceParams(), FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidParams:InputType]"));

	FMetaHumanPerformanceParams Mono;
	Mono.InputType = EMetaHumanPerformanceInputType::MonoFootage;
	TestRejected(*this, TEXT("No view"), Subsystem->GenerateAnimationFromFootage(EmptyFootage, Mono, FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidCameraIndex]"));

	FMetaHumanPerformanceParams Conflicting = Mono;
	Conflicting.EnableOptions.Add(EMetaHumanPerformanceSolveOption::Filtering);
	Conflicting.DisableOptions.Add(EMetaHumanPerformanceSolveOption::Filtering);
	TestRejected(*this, TEXT("Conflicting options"), Subsystem->GenerateAnimationFromFootage(EmptyFootage, Conflicting, FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidParams:SolveOptions]"));

	FMetaHumanPerformanceParams AudioFromFootage;
	AudioFromFootage.InputType = EMetaHumanPerformanceInputType::Audio;
	TestRejected(*this, TEXT("Audio without an audio track"), Subsystem->GenerateAnimationFromFootage(EmptyFootage, AudioFromFootage, FMetaHumanAnimatorOutputLocation()), TEXT("[InputUnavailable]"));
	UFootageCaptureData* NullAudioFootage = NewObject<UFootageCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	NullAudioFootage->AudioTracks.Add(nullptr);
	TestFalse(TEXT("A null audio track is not usable audio"), Subsystem->InspectFootageForPerformance(NullAudioFootage).bHasAudio);
	TestRejected(*this, TEXT("Audio with a null audio track"), Subsystem->GenerateAnimationFromFootage(NullAudioFootage, AudioFromFootage, FMetaHumanAnimatorOutputLocation()), TEXT("[InputUnavailable]"));

	TestRejected(*this, TEXT("No audio"), Subsystem->GenerateAnimationFromAudio(nullptr, FMetaHumanPerformanceAudioParams(), FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidInput]"));
	FMetaHumanPerformanceAudioParams TooIntense;
	TooIntense.MoodIntensity = 2.0f;
	TestRejected(*this, TEXT("Mood intensity out of range"), Subsystem->GenerateAnimationFromAudio(NewObject<USoundWave>(GetTransientPackage(), NAME_None, RF_Transient), TooIntense, FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidParams:MoodIntensity]"));

	UMetaHumanPerformance* Unconfigured = NewObject<UMetaHumanPerformance>(GetTransientPackage(), NAME_None, RF_Transient);
	TestRejected(*this, TEXT("A Performance without footage"), Subsystem->ProcessPerformance(Unconfigured, Mono), TEXT("[InputUnavailable]"));
	TestRejected(*this, TEXT("No Performance"), Subsystem->ProcessPerformance(nullptr, FMetaHumanPerformanceParams()), TEXT("[InvalidInput]"));

	// The toolset's export reports its failure in the result, and logs it.
	AddExpectedError(TEXT("Performance was null."), EAutomationExpectedErrorFlags::Contains, 1, false);
	AddExpectedError(TEXT("bExportFace and bExportBody are both false"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestEqual(TEXT("Exporting no Performance"), Subsystem->ExportPerformanceAnimationSequence(nullptr, FMetaHumanPerformanceAnimationExportOptions()).ErrorCode, EMetaHumanPerformanceAnimationExportErrorCode::InvalidPerformance);
	FMetaHumanPerformanceAnimationExportOptions NothingToExport;
	NothingToExport.bExportFace = false;
	const FMetaHumanPerformanceAnimationExportResult NothingResult = Subsystem->ExportPerformanceAnimationSequence(MakeSolvedPerformance(), NothingToExport);
	TestTrue(TEXT("Exporting nothing"), !NothingResult.bCompleted && NothingResult.ErrorCode == EMetaHumanPerformanceAnimationExportErrorCode::NothingToExport);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_AssetPermissions,
	"MetaHuman.Performance.Scripting.AssetPermissions",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_AssetPermissions::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// A Performance in a folder that the permission lists then make read-only, or hide, as a project such as UEFN does.
	const FString Folder = TEXT("/Game/MetaHumanAnimatorScriptingPermissionTest");
	const FName Owner = TEXT("MetaHumanAnimatorScriptingPermissionTest");
	UPackage* Package = CreatePackage(*(Folder / TEXT("PERF_PermissionTest")));
	UMetaHumanPerformance* Performance = NewObject<UMetaHumanPerformance>(Package, TEXT("PERF_PermissionTest"), RF_Public | RF_Standalone);
	IAssetTools& AssetTools = IAssetTools::Get();
	ON_SCOPE_EXIT
	{
		AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
		AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
		Performance->ClearFlags(RF_Public | RF_Standalone);
		Performance->MarkAsGarbage();
		Package->MarkAsGarbage();
	};

	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(Owner, Folder);
	TestRejected(*this, TEXT("Processing a read-only Performance"), Subsystem->ProcessPerformance(Performance, FMetaHumanPerformanceParams()), TEXT("is read-only"));
	AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);

	AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, Folder);
	TestRejected(*this, TEXT("Processing a hidden Performance"), Subsystem->ProcessPerformance(Performance, FMetaHumanPerformanceParams()), TEXT("is not accessible"));
	AddExpectedError(TEXT("is not accessible"), EAutomationExpectedErrorFlags::Contains, 2, false);
	TestEqual(TEXT("Exporting a hidden Performance"), Subsystem->ExportPerformanceAnimationSequence(Performance, FMetaHumanPerformanceAnimationExportOptions()).ErrorCode, EMetaHumanPerformanceAnimationExportErrorCode::InvalidPerformance);
	Subsystem->GetProcessingReadiness(Performance);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_HeadPoses,
	"MetaHuman.Performance.Scripting.HeadPoses",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_HeadPoses::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanPerformance* Performance = MakeSolvedPerformance();

	const TArray<FMetaHumanPerformanceHeadPose> All = Subsystem->GetHeadPoses(Performance, 0, -1);
	if (!TestEqual(TEXT("One pose per frame"), All.Num(), 3))
	{
		return false;
	}
	TestTrue(TEXT("Frame 0 is solved"), All[0].FrameNumber == 0 && All[0].bIsValid);
	TestTrue(TEXT("Frame 0 has the solved transform"), All[0].Transform.Equals(Performance->AnimationData[0].Pose));
	TestTrue(TEXT("Frame 1 was not processed"), All[1].FrameNumber == 1 && !All[1].bIsValid);
	TestTrue(TEXT("An unsolved frame reports identity"), All[1].Transform.Equals(FTransform::Identity));
	TestTrue(TEXT("Frame 2 has its own transform"), All[2].bIsValid && All[2].Transform.GetTranslation().Equals(FVector(3.0, 2.0, 3.0)));

	const TArray<FMetaHumanPerformanceHeadPose> Middle = Subsystem->GetHeadPoses(Performance, 1, 3);
	TestTrue(TEXT("A range starts at StartFrame and stops before EndFrame"), Middle.Num() == 2 && Middle[0].FrameNumber == 1 && Middle[1].FrameNumber == 2);
	TestTrue(TEXT("An empty range is allowed"), Subsystem->GetHeadPoses(Performance, 3, 3).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_CurvesAndExport,
	"MetaHuman.Performance.Scripting.CurvesAndExport",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_CurvesAndExport::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanPerformance* Performance = MakeSolvedPerformance();
	TestEqual(TEXT("Curve names, sorted"), Subsystem->GetAnimationCurveNames(Performance), TArray<FString>{ TEXT("CTRL_A"), TEXT("CTRL_B") });

	USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient);
	Skeleton->AddCurveMetaData(TEXT("CTRL_A"), false);
	TestEqual(TEXT("The skeleton lacks CTRL_B"), Subsystem->GetCurvesMissingFromSkeleton(Performance, Skeleton), TArray<FString>{ TEXT("CTRL_B") });
	Skeleton->AddCurveMetaData(TEXT("CTRL_B"), false);
	TestTrue(TEXT("A skeleton with every curve lacks none"), Subsystem->GetCurvesMissingFromSkeleton(Performance, Skeleton).IsEmpty());

	UMetaHumanPerformance* Unprocessed = NewObject<UMetaHumanPerformance>(GetTransientPackage(), NAME_None, RF_Transient);
	TestTrue(TEXT("An unprocessed Performance has no curves"), Subsystem->GetAnimationCurveNames(Unprocessed).IsEmpty());
	TestTrue(TEXT("An unprocessed Performance misses no curves"), Subsystem->GetCurvesMissingFromSkeleton(Unprocessed, Skeleton).IsEmpty());

	const FMetaHumanPerformanceExportCapabilities Solved = Subsystem->GetExportCapabilities(Performance);
	TestTrue(TEXT("Face animation can be exported"), Solved.bCanExportFaceAnimation);
	TestFalse(TEXT("There is no body animation"), Solved.bCanExportBodyAnimation);
	TestTrue(TEXT("Head movement can be exported"), Solved.bCanExportHeadMovement);
	TestFalse(TEXT("No footage, so no video track"), Solved.bCanExportVideoTrack);
	TestFalse(TEXT("No footage, so no depth track"), Solved.bCanExportDepthTrack);
	TestFalse(TEXT("No audio track"), Solved.bCanExportAudioTrack);
	TestFalse(TEXT("No Identity"), Solved.bCanExportIdentity);
	TestFalse(TEXT("No calibration, so no lens distortion"), Solved.bCanExportLensDistortion);

	const FMetaHumanPerformanceExportCapabilities Nothing = Subsystem->GetExportCapabilities(Unprocessed);
	TestFalse(TEXT("An unprocessed Performance exports no face animation"), Nothing.bCanExportFaceAnimation);
	TestFalse(TEXT("An unprocessed Performance exports no head movement"), Nothing.bCanExportHeadMovement);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_ProcessingReadiness,
	"MetaHuman.Performance.Scripting.ProcessingReadiness",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_ProcessingReadiness::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanPerformance* Performance = NewObject<UMetaHumanPerformance>(GetTransientPackage(), NAME_None, RF_Transient);
	const FMetaHumanPerformanceProcessingReadiness Readiness = Subsystem->GetProcessingReadiness(Performance);
	TestFalse(TEXT("A Performance without input cannot be processed"), Readiness.bCanProcess);
	TestEqual(TEXT("The reason is the Process button's tooltip"), Readiness.Reason, Performance->GetCannotProcessTooltipText().ToString());
	TestFalse(TEXT("There is a reason"), Readiness.Reason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_PreservesMonoModels,
	"MetaHuman.Performance.Scripting.PreservesMonoModels",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_PreservesMonoModels::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// A mono Performance with custom face models. Its footage has no views, so ProcessPerformance passes validation and
	// configures the asset, then StartPipeline refuses it: the configuration it leaves behind is what is checked.
	auto MakeCustomMonoPerformance = [](bool bInBodyTracking)
	{
		UMetaHumanPerformance* Performance = NewObject<UMetaHumanPerformance>(GetTransientPackage(), NAME_None, RF_Transient);
		Performance->FootageCaptureData = NewObject<UFootageCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
		Performance->InputType = EDataInputType::MonoFootage;
		Performance->bBodyTracking = bInBodyTracking;
		Performance->MonocularAnimationPipelineModels.FaceDetector = FSoftObjectPath(TEXT("/Game/CustomModels/FaceDetector.FaceDetector"));
		Performance->MonocularAnimationPipelineModels.FaceHeadPoseTracker = FSoftObjectPath(TEXT("/Game/CustomModels/HeadPoseTracker.HeadPoseTracker"));
		Performance->MonocularAnimationPipelineModels.FaceSolver = FSoftObjectPath(TEXT("/Game/CustomModels/FaceSolver.FaceSolver"));
		return Performance;
	};

	FMetaHumanPerformanceParams Mono;
	Mono.InputType = EMetaHumanPerformanceInputType::MonoFootage;

	UMetaHumanPerformance* Unchanged = MakeCustomMonoPerformance(false);
	TestRejected(*this, TEXT("Processing footage without views"), Subsystem->ProcessPerformance(Unchanged, Mono), TEXT("[PipelineStartFailed]"));
	TestEqual(TEXT("The custom face detector is kept"), Unchanged->MonocularAnimationPipelineModels.FaceDetector.ToString(), FString(TEXT("/Game/CustomModels/FaceDetector.FaceDetector")));
	TestEqual(TEXT("The custom head pose tracker is kept"), Unchanged->MonocularAnimationPipelineModels.FaceHeadPoseTracker.ToString(), FString(TEXT("/Game/CustomModels/HeadPoseTracker.HeadPoseTracker")));
	TestEqual(TEXT("The custom face solver is kept"), Unchanged->MonocularAnimationPipelineModels.FaceSolver.ToString(), FString(TEXT("/Game/CustomModels/FaceSolver.FaceSolver")));

	// Turning body tracking off is a real change, which selects the models that match the new state.
	FMetaHumanPerformanceParams DisableBodyTracking = Mono;
	DisableBodyTracking.DisableOptions.Add(EMetaHumanPerformanceSolveOption::BodyTracking);
	UMetaHumanPerformance* Changed = MakeCustomMonoPerformance(true);
	TestRejected(*this, TEXT("Processing footage without views, disabling body tracking"), Subsystem->ProcessPerformance(Changed, DisableBodyTracking), TEXT("[PipelineStartFailed]"));
	TestFalse(TEXT("Body tracking is off"), Changed->bBodyTracking);
	const FMonocularAnimationPipelineModels DefaultModels;
	TestEqual(TEXT("The default face detector is selected"), Changed->MonocularAnimationPipelineModels.FaceDetector.ToString(), DefaultModels.FaceDetector.ToString());
	TestEqual(TEXT("The default face solver is selected"), Changed->MonocularAnimationPipelineModels.FaceSolver.ToString(), DefaultModels.FaceSolver.ToString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingPerformance_ApiContract,
	"MetaHuman.Performance.Scripting.ApiContract",
	UE::MetaHumanAnimatorScripting::Private::PerformanceTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingPerformance_ApiContract::RunTest(const FString& InParameters)
{
	const UClass* SubsystemClass = UMetaHumanAnimatorScriptingSubsystem::StaticClass();
	TestTrue(TEXT("The subsystem is a toolset provider"), SubsystemClass->ImplementsInterface(UToolsetProvider::StaticClass()));

	for (const TCHAR* FunctionName : { TEXT("GetProcessingReadiness"), TEXT("GetHeadPoses"), TEXT("GetExportCapabilities"), TEXT("GetAnimationCurveNames"), TEXT("GetCurvesMissingFromSkeleton"),
		TEXT("RemovePart"), TEXT("ResetTemplateMesh"), TEXT("GetMarkerCurves"), TEXT("SetMarkerCurveState"), TEXT("SetMarkerCurvePoints"),
		TEXT("CreateIdentityFromFootage"), TEXT("AddIdentityTeethPose"), TEXT("PromoteAndTrackFrame"), TEXT("ConformIdentityFace"), TEXT("InspectIdentity"), TEXT("GenerateIdentityRig"), TEXT("FitIdentityTeeth"), TEXT("PrepareIdentityForPerformance"),
		TEXT("InspectFootageForPerformance"), TEXT("GenerateAnimationFromFootage"), TEXT("GenerateAnimationFromAudio"), TEXT("ProcessPerformance"), TEXT("ExportPerformanceAnimationSequence") })
	{
		const UFunction* Function = SubsystemClass->FindFunctionByName(FunctionName);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), FunctionName), Function) || !Function)
		{
			continue;
		}
		TestFalse(FString::Printf(TEXT("%s is not BlueprintCallable"), FunctionName), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
#if WITH_EDITORONLY_DATA
		TestTrue(FString::Printf(TEXT("%s is PythonCallable"), FunctionName), Function->HasMetaData(TEXT("PythonCallable")));
		TestTrue(FString::Printf(TEXT("%s is AICallable"), FunctionName), Function->HasMetaData(TEXT("AICallable")));
#endif
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
