// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingSubsystem.h"
#include "MetaHumanAnimatorScriptingIdentityAsyncResult.h"

#include "Algo/AnyOf.h"
#include "Algo/IsSorted.h"
#include "CaptureData.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/StaticMesh.h"
#include "FrameTrackingContourData.h"
#include "IAssetTools.h"
#include "LandmarkConfigIdentityHelper.h"
#include "MetaHumanContourData.h"
#include "MetaHumanContourDataVersion.h"
#include "MetaHumanIdentity.h"
#include "MetaHumanIdentityParts.h"
#include "MetaHumanIdentityPose.h"
#include "MetaHumanIdentityPromotedFrames.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Misc/AutomationTest.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "RHIGlobals.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils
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
/** A transactional, transient Identity with a Face, so changes can be undone as they would on an asset. */
static UMetaHumanIdentity* MakeIdentityWithFace()
{
	UMetaHumanIdentity* Identity = NewObject<UMetaHumanIdentity>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	Identity->GetOrCreatePartOfClass(UMetaHumanIdentityFace::StaticClass());
	Identity->FindPartOfClass<UMetaHumanIdentityFace>()->SetFlags(RF_Transactional);
	return Identity;
}

/** Adds a Neutral pose with one promoted frame whose markers are the default Neutral pose markers, as a new footage frame gets them. Returns the frame. */
static UMetaHumanIdentityPromotedFrame* AddFrameWithMarkers(UMetaHumanIdentity* Identity)
{
	UMetaHumanIdentityFace* Face = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	UMetaHumanIdentityPose* Pose = NewObject<UMetaHumanIdentityPose>(Face, NAME_None, RF_Transactional);
	Face->AddPoseOfType(EIdentityPoseType::Neutral, Pose);

	UMeshCaptureData* CaptureData = NewObject<UMeshCaptureData>(Pose);
	CaptureData->TargetMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	Pose->SetCaptureData(CaptureData);

	int32 FrameNumber = 0;
	UMetaHumanIdentityPromotedFrame* Frame = Pose->AddNewPromotedFrame(FrameNumber);
	Frame->ContourData->SetFlags(RF_Transactional);

	const FLandmarkConfigIdentityHelper ConfigHelper;
	const FFrameTrackingContourData Markers = ConfigHelper.GetDefaultContourDataFromConfig(FVector2D(1280.0, 720.0), ECurvePresetType::Identity_NeutralPose);
	Frame->InitializeMarkersFromParsedConfig(Markers, FMetaHumanContourDataVersion::GetContourDataVersionString());
	return Frame;
}

static const FMetaHumanIdentityMarkerCurve* FindCurve(const TArray<FMetaHumanIdentityMarkerCurve>& InCurves, const FString& InName)
{
	return InCurves.FindByPredicate([&InName](const FMetaHumanIdentityMarkerCurve& Curve) { return Curve.Name == InName; });
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_RemovePart,
	"MetaHuman.Identity.Scripting.RemovePart",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_RemovePart::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	UMetaHumanIdentityPart* Face = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	TestNotNull(TEXT("The Identity starts with a Face"), Face);

	Subsystem->RemovePart(Identity, EMetaHumanAnimatorIdentityPart::Face);
	TestNull(TEXT("The Face is removed"), Identity->FindPartOfClass<UMetaHumanIdentityFace>());

	TestTrue(TEXT("Removing is one undo step"), GEditor->UndoTransaction());
	TestTrue(TEXT("Undo brings the Face back"), Identity->FindPartOfClass<UMetaHumanIdentityFace>() == Face);

	AddExpectedError(TEXT("[NotFound:Part] Identity '"), EAutomationExpectedErrorFlags::Contains, 1, false);
	Subsystem->RemovePart(Identity, EMetaHumanAnimatorIdentityPart::Body);

	AddExpectedError(TEXT("[InvalidArgument:Identity] Identity is null."), EAutomationExpectedErrorFlags::Contains, 1, false);
	Subsystem->RemovePart(nullptr, EMetaHumanAnimatorIdentityPart::Face);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_ResetTemplateMeshAndFitIdentityTeeth,
	"MetaHuman.Identity.Scripting.ResetTemplateMeshAndFitIdentityTeeth",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_ResetTemplateMeshAndFitIdentityTeeth::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	UMetaHumanIdentityFace* Face = Identity->FindPartOfClass<UMetaHumanIdentityFace>();
	Face->bIsConformed = true;

	Subsystem->ResetTemplateMesh(Identity);
	TestFalse(TEXT("After the reset the Face is not conformed"), static_cast<bool>(Face->bIsConformed));


	// A new Face has no rig, so its teeth cannot be fitted.
	TestRejected(*this, TEXT("Fitting teeth without a rig"), Subsystem->FitIdentityTeeth(Identity), TEXT("[InvalidState:CannotFitTeeth] The identity has no generated rig. Call GenerateIdentityRig first."));

	UMetaHumanIdentity* WithoutFace = NewObject<UMetaHumanIdentity>(GetTransientPackage(), NAME_None, RF_Transient);
	AddExpectedError(TEXT("has no Face part."), EAutomationExpectedErrorFlags::Contains, 1);
	Subsystem->ResetTemplateMesh(WithoutFace);
	TestRejected(*this, TEXT("Fitting teeth without a Face"), Subsystem->FitIdentityTeeth(WithoutFace), TEXT("[InvalidState:NoFacePart]"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_Markers,
	"MetaHuman.Identity.Scripting.Markers",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_Markers::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;
	constexpr EIdentityPoseType Neutral = EIdentityPoseType::Neutral;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	UMetaHumanIdentityPromotedFrame* Frame = AddFrameWithMarkers(Identity);

	const TArray<FMetaHumanIdentityMarkerCurve> Curves = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
	if (!TestTrue(TEXT("The default markers are listed"), Curves.Num() > 2))
	{
		return false;
	}
	TestTrue(TEXT("Sorted by name"), Algo::IsSorted(Curves, [](const FMetaHumanIdentityMarkerCurve& A, const FMetaHumanIdentityMarkerCurve& B) { return A.Name < B.Name; }));

	// A curve between two key points, as most face curves are, and its start key point.
	const FMetaHumanIdentityMarkerCurve* FoundCurve = Curves.FindByPredicate([](const FMetaHumanIdentityMarkerCurve& Curve)
	{
		return !Curve.bIsKeyPoint && !Curve.StartKeyPoint.IsEmpty() && !Curve.EndKeyPoint.IsEmpty() && !Curve.ControlPoints.IsEmpty();
	});
	if (!TestNotNull(TEXT("A curve between key points"), FoundCurve) || !FoundCurve)
	{
		return false;
	}
	const FString CurveName = FoundCurve->Name;
	const FString StartKeyPoint = FoundCurve->StartKeyPoint;
	const FMetaHumanIdentityMarkerCurve* KeyPoint = FindCurve(Curves, StartKeyPoint);
	if (!TestTrue(TEXT("Its start key point is a key point with one control point"), KeyPoint && KeyPoint->bIsKeyPoint && KeyPoint->ControlPoints.Num() == 1) || !KeyPoint)
	{
		return false;
	}
	const FVector2D KeyPointTarget = KeyPoint->ControlPoints[0] + FVector2D(5.0, -5.0);

	// State: flipped from its current one, since a change that changes nothing is no undo step. The start key point is
	// active exactly while an active curve uses it.
	const bool bWasActive = FoundCurve->bActive;
	const bool bWasVisible = FoundCurve->bVisible;
	Subsystem->SetMarkerCurveState(Identity, Neutral, 0, CurveName, !bWasActive, !bWasVisible);
	const TArray<FMetaHumanIdentityMarkerCurve> AfterState = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
	const FMetaHumanIdentityMarkerCurve* Changed = FindCurve(AfterState, CurveName);
	TestTrue(TEXT("The curve takes the new state"), Changed && Changed->bActive == !bWasActive && Changed->bVisible == !bWasVisible);
	const bool bActiveCurveUsesKeyPoint = Algo::AnyOf(AfterState, [&StartKeyPoint](const FMetaHumanIdentityMarkerCurve& Curve)
	{
		return (Curve.StartKeyPoint == StartKeyPoint || Curve.EndKeyPoint == StartKeyPoint) && Curve.bActive;
	});
	const FMetaHumanIdentityMarkerCurve* KeyPointAfterState = FindCurve(AfterState, StartKeyPoint);
	TestTrue(TEXT("The key point is active exactly when an active curve uses it"), KeyPointAfterState && KeyPointAfterState->bActive == bActiveCurveUsesKeyPoint);
	TestTrue(TEXT("Setting the state is one undo step"), GEditor->UndoTransaction());
	const FTrackingContour& RestoredState = Frame->ContourData->FrameTrackingContourData.TrackingContours[CurveName];
	TestTrue(TEXT("Undo restores the curve's state"), RestoredState.State.bActive == bWasActive && RestoredState.State.bVisible == bWasVisible);
	// Points: moving every control point by an offset, as a drag does.
	const TArray<FMetaHumanIdentityMarkerCurve> BeforeMove = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
	TArray<FVector2D> Moved = FindCurve(BeforeMove, CurveName)->ControlPoints;
	for (FVector2D& Point : Moved)
	{
		Point += FVector2D(0.0, 20.0);
	}
	Subsystem->SetMarkerCurvePoints(Identity, Neutral, 0, CurveName, Moved);
	const TArray<FMetaHumanIdentityMarkerCurve> AfterMove = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
	const FMetaHumanIdentityMarkerCurve* MovedCurve = FindCurve(AfterMove, CurveName);
	TestTrue(TEXT("The control points moved"), MovedCurve && MovedCurve->ControlPoints == Moved);
	TestTrue(TEXT("The curve is marked as edited by hand"), MovedCurve && MovedCurve->bManuallyModified);
	{
		TestTrue(TEXT("Moving is one undo step"), GEditor->UndoTransaction());
		const TArray<FMetaHumanIdentityMarkerCurve> AfterUndo = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
		const FMetaHumanIdentityMarkerCurve* RestoredCurve = FindCurve(AfterUndo, CurveName);
		TestTrue(TEXT("Undo restores the control points"), RestoredCurve && RestoredCurve->ControlPoints == FindCurve(BeforeMove, CurveName)->ControlPoints);
	}

	Subsystem->SetMarkerCurvePoints(Identity, Neutral, 0, StartKeyPoint, { KeyPointTarget });
	const TArray<FMetaHumanIdentityMarkerCurve> AfterKeyPointMove = Subsystem->GetMarkerCurves(Identity, Neutral, 0);
	const FMetaHumanIdentityMarkerCurve* MovedKeyPoint = FindCurve(AfterKeyPointMove, StartKeyPoint);
	TestTrue(TEXT("A key point moves"), MovedKeyPoint && MovedKeyPoint->ControlPoints == TArray<FVector2D>{ KeyPointTarget });

	// Rejects.
	AddExpectedError(TEXT("control points, but 0 positions were passed."), EAutomationExpectedErrorFlags::Contains, 1, false);
	Subsystem->SetMarkerCurvePoints(Identity, Neutral, 0, CurveName, {});
	AddExpectedError(TEXT("[InvalidArgument:Positions] Position 0 is not a finite number of pixels."), EAutomationExpectedErrorFlags::Contains, 1, false);
	Subsystem->SetMarkerCurvePoints(Identity, Neutral, 0, StartKeyPoint, { FVector2D(NAN, 1) });
	AddExpectedError(TEXT("is a key point: its state follows the curves that start or end at it."), EAutomationExpectedErrorFlags::Contains, 1, false);
	Subsystem->SetMarkerCurveState(Identity, Neutral, 0, StartKeyPoint, false, false);
	AddExpectedError(TEXT("[NotFound:CurveName] The frame has no marker curve 'crv_missing'."), EAutomationExpectedErrorFlags::Contains, 2, false);
	Subsystem->SetMarkerCurveState(Identity, Neutral, 0, TEXT("crv_missing"), true, true);
	Subsystem->SetMarkerCurvePoints(Identity, Neutral, 0, TEXT("crv_missing"), {});
	AddExpectedError(TEXT("[InvalidArgument:FrameIndex] The Neutral pose has 1 promoted frames, so there is no frame 1."), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("A missing frame lists nothing"), Subsystem->GetMarkerCurves(Identity, Neutral, 1).IsEmpty());
	AddExpectedError(TEXT("[NotFound:Pose] The Face of Identity '"), EAutomationExpectedErrorFlags::Contains, 1, false);
	TestTrue(TEXT("A missing pose lists nothing"), Subsystem->GetMarkerCurves(Identity, EIdentityPoseType::Teeth, 0).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_Inspect,
	"MetaHuman.Identity.Scripting.Inspect",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_Inspect::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	auto TestLedgerShape = [this](const TCHAR* InWhat, const FMetaHumanIdentityInspectionResult& InInspection)
	{
		const UEnum* Stages = StaticEnum<EMetaHumanIdentityGateStage>();
		if (!TestEqual(FString::Printf(TEXT("%s: one row per stage"), InWhat), InInspection.GateLedger.Num(), static_cast<int32>(Stages->NumEnums() - 1)))
		{
			return;
		}
		for (const FMetaHumanIdentityGate& Gate : InInspection.GateLedger)
		{
			TestEqual(FString::Printf(TEXT("%s: a reason exactly when blocked"), InWhat), Gate.BlockingReason.IsEmpty(), Gate.bSatisfied);
		}
	};

	// No Face: every stage is blocked, and Components names the verb to call.
	UMetaHumanIdentity* Empty = NewObject<UMetaHumanIdentity>(GetTransientPackage(), NAME_None, RF_Transient);
	const FMetaHumanIdentityInspectionResult EmptyInspection = Subsystem->InspectIdentity(Empty);
	TestLedgerShape(TEXT("No Face"), EmptyInspection);
	TestTrue(TEXT("No Face: nothing is satisfied"), !Algo::AnyOf(EmptyInspection.GateLedger, [](const FMetaHumanIdentityGate& Gate) { return Gate.bSatisfied; }));
	TestTrue(TEXT("No Face: Components names CreateIdentityFromFootage"), !EmptyInspection.GateLedger.IsEmpty() && EmptyInspection.GateLedger[0].BlockingReason.Contains(TEXT("CreateIdentityFromFootage")));
	TestTrue(TEXT("No Face: Components names CreateIdentityFromMesh"), !EmptyInspection.GateLedger.IsEmpty() && EmptyInspection.GateLedger[0].BlockingReason.Contains(TEXT("CreateIdentityFromMesh")));
	TestEqual(TEXT("No Face: no source"), EmptyInspection.SourceKind, EMetaHumanIdentitySourceKind::None);
	TestTrue(TEXT("No Face: no poses"), EmptyInspection.Poses.IsEmpty());

	// A mesh-based Neutral pose with one promoted frame.
	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	AddFrameWithMarkers(Identity);
	const FMetaHumanIdentityInspectionResult Inspection = Subsystem->InspectIdentity(Identity);
	TestLedgerShape(TEXT("Mesh pose"), Inspection);
	TestEqual(TEXT("Mesh pose: the source is a mesh"), Inspection.SourceKind, EMetaHumanIdentitySourceKind::Mesh);
	if (TestEqual(TEXT("Mesh pose: one pose"), Inspection.Poses.Num(), 1))
	{
		TestEqual(TEXT("Mesh pose: it is the Neutral pose"), Inspection.Poses[0].PoseType, EIdentityPoseType::Neutral);
		TestEqual(TEXT("Mesh pose: one promoted frame"), Inspection.Poses[0].PromotedFrameCount, 1);
	}
	const FMetaHumanIdentityGate* Conformed = Inspection.GateLedger.FindByPredicate([](const FMetaHumanIdentityGate& Gate) { return Gate.Stage == EMetaHumanIdentityGateStage::ConformedFace; });
	TestTrue(TEXT("Mesh pose: the face is not conformed"), Conformed && !Conformed->bSatisfied);
	const FMetaHumanIdentityGate* Tracked = Inspection.GateLedger.FindByPredicate([](const FMetaHumanIdentityGate& Gate) { return Gate.Stage == EMetaHumanIdentityGateStage::TrackedNeutral; });
	TestTrue(TEXT("Mesh pose: tracking is fixable from script, with PromoteAndTrackCameraFrame"),
		Tracked && !Tracked->bSatisfied && Tracked->bCallerFixable && Tracked->BlockingReason.Contains(TEXT("PromoteAndTrackCameraFrame")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_FootageWorkflowRejects,
	"MetaHuman.Identity.Scripting.FootageWorkflowRejects",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_FootageWorkflowRejects::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// Every verb rejects on its result, without changing the Identity.
	TestRejected(*this, TEXT("Create without footage"), Subsystem->CreateIdentityFromFootage(nullptr, false, FMetaHumanAnimatorOutputLocation()), TEXT("[InvalidParams:CaptureData]"));
	UFootageCaptureData* EmptyFootage = NewObject<UFootageCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	TestRejected(*this, TEXT("Create from unverified footage"), Subsystem->CreateIdentityFromFootage(EmptyFootage, false, FMetaHumanAnimatorOutputLocation()), TEXT("[InputUnavailable]"));

	// A Face without poses.
	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	TestRejected(*this, TEXT("Teeth pose without a Neutral pose"), Subsystem->AddIdentityTeethPose(Identity), TEXT("[InvalidState:NoNeutralPose]"));
	TestRejected(*this, TEXT("Promote without a pose"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Neutral, 0, true, FMetaHumanIdentityFrameTrackingOptions()), TEXT("[InvalidState:NoPose]"));
	TestRejected(*this, TEXT("Conform without tracked frames"), Subsystem->ConformIdentityFace(Identity), TEXT("[InvalidState:NotReadyToConform]"));
	TestRejected(*this, TEXT("Rig an unconformed face"), Subsystem->GenerateIdentityRig(Identity), TEXT("[InvalidState:NotConformed]"));
	TestRejected(*this, TEXT("Fit teeth without a rig"), Subsystem->FitIdentityTeeth(Identity), TEXT("[InvalidState:CannotFitTeeth]"));
	TestRejected(*this, TEXT("Prepare without a rig"), Subsystem->PrepareIdentityForPerformance(Identity), TEXT("[InvalidState:NotAutoRigged]"));

	// A mesh-based Neutral pose: no footage frames, and no Teeth pose.
	AddFrameWithMarkers(Identity);
	TestRejected(*this, TEXT("Promote on a mesh pose"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Neutral, 0, true, FMetaHumanIdentityFrameTrackingOptions()), TEXT("[Unsupported:SourceData]"));
	TestRejected(*this, TEXT("Promote on a mesh pose names the camera frame function"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Neutral, 0, true, FMetaHumanIdentityFrameTrackingOptions()), TEXT("PromoteAndTrackCameraFrame"));
	TestRejected(*this, TEXT("Promote on a missing Teeth pose"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Teeth, 0, true, FMetaHumanIdentityFrameTrackingOptions()), TEXT("[InvalidState:NoPose]"));
	TestRejected(*this, TEXT("Promote on a Custom pose"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Custom, 0, true, FMetaHumanIdentityFrameTrackingOptions()), TEXT("[InvalidParams:PoseType]"));
	TestRejected(*this, TEXT("Teeth pose from a mesh pose"), Subsystem->AddIdentityTeethPose(Identity), TEXT("[InvalidState:NoNeutralPose]"));

	const TCHAR* NullIdentity = TEXT("[InvalidParams:Identity]");
	TestRejected(*this, TEXT("Teeth pose for null"), Subsystem->AddIdentityTeethPose(nullptr), NullIdentity);
	TestRejected(*this, TEXT("Conform null"), Subsystem->ConformIdentityFace(nullptr), NullIdentity);
	TestRejected(*this, TEXT("Rig null"), Subsystem->GenerateIdentityRig(nullptr), NullIdentity);
	TestRejected(*this, TEXT("Fit teeth of null"), Subsystem->FitIdentityTeeth(nullptr), NullIdentity);
	TestRejected(*this, TEXT("Prepare null"), Subsystem->PrepareIdentityForPerformance(nullptr), NullIdentity);	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_MeshWorkflowRejects,
	"MetaHuman.Identity.Scripting.MeshWorkflowRejects",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_MeshWorkflowRejects::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	TestRejected(*this, TEXT("Create without a mesh"), Subsystem->CreateIdentityFromMesh(nullptr), TEXT("[InvalidParams:Mesh]"));
	UMetaHumanIdentity* NotAMesh = NewObject<UMetaHumanIdentity>(GetTransientPackage(), NAME_None, RF_Transient);
	TestRejected(*this, TEXT("Create from an object that is not a mesh"), Subsystem->CreateIdentityFromMesh(NotAMesh), TEXT("is a MetaHumanIdentity, not a Static or Skeletal Mesh or Mesh Capture Data"));
	UMeshCaptureData* CaptureDataWithoutMesh = NewObject<UMeshCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	TestRejected(*this, TEXT("Create from Mesh Capture Data without a mesh"), Subsystem->CreateIdentityFromMesh(CaptureDataWithoutMesh), TEXT("has no Static or Skeletal Mesh"));
	UMeshCaptureData* CaptureDataOfNotAMesh = NewObject<UMeshCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	CaptureDataOfNotAMesh->TargetMesh = NotAMesh;
	TestRejected(*this, TEXT("Create from Mesh Capture Data whose target is not a mesh"), Subsystem->CreateIdentityFromMesh(CaptureDataOfNotAMesh), TEXT("has no Static or Skeletal Mesh"));

	TestRejected(*this, TEXT("Camera frame on null"), Subsystem->PromoteAndTrackCameraFrame(nullptr, EIdentityPoseType::Neutral, true), TEXT("[InvalidParams:Identity]"));
	TestRejected(*this, TEXT("Camera frame without a Face"), Subsystem->PromoteAndTrackCameraFrame(NotAMesh, EIdentityPoseType::Neutral, true), TEXT("[InvalidState:NoFacePart]"));
	UMetaHumanIdentity* Identity = MakeIdentityWithFace();
	TestRejected(*this, TEXT("Camera frame without a pose"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true), TEXT("[InvalidState:NoPose]"));
	TestRejected(*this, TEXT("Camera frame on a Custom pose"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Custom, true), TEXT("[InvalidParams:PoseType]"));

	// A footage-based Neutral pose has no mesh to render. Its empty footage has no device class, which MetaHumanConfig warns about.
	AddExpectedError(TEXT("Unspecified device class, assuming iPhone 13"), EAutomationExpectedErrorFlags::Contains, 1, false);
	UMetaHumanIdentity* FootageIdentity = MakeIdentityWithFace();
	UMetaHumanIdentityFace* FootageFace = FootageIdentity->FindPartOfClass<UMetaHumanIdentityFace>();
	UMetaHumanIdentityPose* FootagePose = NewObject<UMetaHumanIdentityPose>(FootageFace, NAME_None, RF_Transactional);
	FootageFace->AddPoseOfType(EIdentityPoseType::Neutral, FootagePose);
	FootagePose->SetCaptureData(NewObject<UFootageCaptureData>(FootagePose));
	TestRejected(*this, TEXT("Camera frame on a footage pose names the footage function"), Subsystem->PromoteAndTrackCameraFrame(FootageIdentity, EIdentityPoseType::Neutral, true), TEXT("PromoteAndTrackFrame with a footage frame number"));

	// Mesh Capture Data without a mesh.
	UMetaHumanIdentity* NoMeshIdentity = MakeIdentityWithFace();
	UMetaHumanIdentityFace* NoMeshFace = NoMeshIdentity->FindPartOfClass<UMetaHumanIdentityFace>();
	UMetaHumanIdentityPose* NoMeshPose = NewObject<UMetaHumanIdentityPose>(NoMeshFace, NAME_None, RF_Transactional);
	NoMeshFace->AddPoseOfType(EIdentityPoseType::Neutral, NoMeshPose);
	NoMeshPose->SetCaptureData(NewObject<UMeshCaptureData>(NoMeshPose));
	TestRejected(*this, TEXT("Camera frame of Mesh Capture Data without a mesh"), Subsystem->PromoteAndTrackCameraFrame(NoMeshIdentity, EIdentityPoseType::Neutral, true), TEXT("has no Static or Skeletal Mesh"));

	// A mesh-based Neutral pose: views are checked before anything is promoted.
	AddFrameWithMarkers(Identity);
	UMetaHumanIdentityPose* MeshPose = Identity->FindPartOfClass<UMetaHumanIdentityFace>()->FindPoseByType(EIdentityPoseType::Neutral);
	FMetaHumanIdentityCameraView NoFieldOfView;
	NoFieldOfView.FieldOfView = 0.0f;
	TestRejected(*this, TEXT("A field of view of 0"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true, NoFieldOfView), TEXT("[InvalidParams:View]"));
	FMetaHumanIdentityCameraView WideFieldOfView;
	WideFieldOfView.FieldOfView = 171.0f;
	TestRejected(*this, TEXT("A field of view over 170"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true, WideFieldOfView), TEXT("[InvalidParams:View]"));
	FMetaHumanIdentityCameraView NotFinite;
	NotFinite.bAutomatic = false;
	NotFinite.Location = FVector(NAN, 0.0, 0.0);
	TestRejected(*this, TEXT("A location that is not finite"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true, NotFinite), TEXT("[InvalidParams:View]"));
	if (GUsingNullRHI)
	{
		TestRejected(*this, TEXT("Rendering without a renderer"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true), TEXT("[Unsupported:NoRenderer]"));
	}
	TestEqual(TEXT("A rejected camera frame promotes nothing"), MeshPose->PromotedFrames.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanAnimatorScriptingIdentity_AssetPermissions,
	"MetaHuman.Identity.Scripting.AssetPermissions",
	UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils::TestFlags)

bool FMetaHumanAnimatorScriptingIdentity_AssetPermissions::RunTest(const FString& InParameters)
{
	using namespace UE::MetaHumanAnimatorScripting::Private::IdentityTestUtils;

	UMetaHumanAnimatorScriptingSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	// An Identity and footage in a folder that the permission lists then make read-only, or hide, as a project such as UEFN does.
	const FString Folder = TEXT("/Game/MetaHumanAnimatorScriptingIdentityPermissionTest");
	const FName Owner = TEXT("MetaHumanAnimatorScriptingIdentityPermissionTest");
	UPackage* IdentityPackage = CreatePackage(*(Folder / TEXT("ID_PermissionTest")));
	UMetaHumanIdentity* Identity = NewObject<UMetaHumanIdentity>(IdentityPackage, TEXT("ID_PermissionTest"), RF_Public | RF_Standalone);
	UPackage* FootagePackage = CreatePackage(*(Folder / TEXT("CD_PermissionTest")));
	UFootageCaptureData* Footage = NewObject<UFootageCaptureData>(FootagePackage, TEXT("CD_PermissionTest"), RF_Public | RF_Standalone);
	UPackage* MeshPackage = CreatePackage(*(Folder / TEXT("SM_PermissionTest")));
	UStaticMesh* Mesh = NewObject<UStaticMesh>(MeshPackage, TEXT("SM_PermissionTest"), RF_Public | RF_Standalone);
	UPackage* MeshCaptureDataPackage = CreatePackage(*(Folder / TEXT("MCD_PermissionTest")));
	UMeshCaptureData* HiddenMeshCaptureData = NewObject<UMeshCaptureData>(MeshCaptureDataPackage, TEXT("MCD_PermissionTest"), RF_Public | RF_Standalone);
	HiddenMeshCaptureData->TargetMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	// Accessible itself, but its mesh is in the hidden folder.
	UMeshCaptureData* CaptureDataOfHiddenMesh = NewObject<UMeshCaptureData>(GetTransientPackage(), NAME_None, RF_Transient);
	CaptureDataOfHiddenMesh->TargetMesh = Mesh;
	IAssetTools& AssetTools = IAssetTools::Get();
	ON_SCOPE_EXIT
	{
		AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
		AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
		for (UObject* Object : { static_cast<UObject*>(Identity), static_cast<UObject*>(Footage), static_cast<UObject*>(Mesh), static_cast<UObject*>(HiddenMeshCaptureData) })
		{
			Object->ClearFlags(RF_Public | RF_Standalone);
			Object->MarkAsGarbage();
		}
		IdentityPackage->MarkAsGarbage();
		FootagePackage->MarkAsGarbage();
		MeshPackage->MarkAsGarbage();
		MeshCaptureDataPackage->MarkAsGarbage();
	};

	AssetTools.GetWritableFolderPermissionList()->AddDenyListItem(Owner, Folder);
	TestRejected(*this, TEXT("Conforming a read-only Identity"), Subsystem->ConformIdentityFace(Identity), TEXT("is read-only"));
	TestRejected(*this, TEXT("Promoting a frame on a read-only Identity"), Subsystem->PromoteAndTrackFrame(Identity, EIdentityPoseType::Neutral, 0, true), TEXT("is read-only"));
	TestRejected(*this, TEXT("Promoting a camera frame on a read-only Identity"), Subsystem->PromoteAndTrackCameraFrame(Identity, EIdentityPoseType::Neutral, true), TEXT("is read-only"));
	AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);

	AssetTools.GetFolderPermissionList()->AddDenyListItem(Owner, Folder);
	TestRejected(*this, TEXT("Creating an Identity from hidden footage"), Subsystem->CreateIdentityFromFootage(Footage), TEXT("is not accessible"));
	TestRejected(*this, TEXT("Creating an Identity from a hidden mesh"), Subsystem->CreateIdentityFromMesh(Mesh), TEXT("is not accessible"));
	TestRejected(*this, TEXT("Creating an Identity from hidden Mesh Capture Data"), Subsystem->CreateIdentityFromMesh(HiddenMeshCaptureData), TEXT("is not accessible"));
	TestRejected(*this, TEXT("Creating an Identity from Mesh Capture Data of a hidden mesh"), Subsystem->CreateIdentityFromMesh(CaptureDataOfHiddenMesh), TEXT("is not accessible"));
	// InspectIdentity raises its error, which only a script call sees; a rejected inspection returns no gates, where an accepted one lists all of them.
	TestTrue(TEXT("Inspecting a hidden Identity"), Subsystem->InspectIdentity(Identity).GateLedger.IsEmpty());

	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
