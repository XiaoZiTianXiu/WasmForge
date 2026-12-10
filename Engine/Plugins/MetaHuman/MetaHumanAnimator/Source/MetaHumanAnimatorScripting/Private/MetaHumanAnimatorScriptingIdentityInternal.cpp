// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAnimatorScriptingIdentityInternal.h"

#include "Algo/AnyOf.h"
#include "CaptureData.h"
#include "MetaHumanIdentity.h"
#include "MetaHumanTemplateMeshComponent.h"
#include "MetaHumanFaceFittingSolver.h"
#include "MetaHumanIdentityErrorCode.h"
#include "MetaHumanIdentityParts.h"
#include "MetaHumanIdentityPose.h"
#include "MetaHumanIdentityPromotedFrames.h"

namespace UE::MetaHumanAnimatorScripting::Private
{

FString MakeIdentityError(const TCHAR* InLabel, const FString& InCondition, const FString& InRecovery)
{
	return FString::Printf(TEXT("[%s] %s %s"), InLabel, *InCondition, *InRecovery);
}

/** Adds a gate row describing a satisfied stage. */
static void AddSatisfiedGate(TArray<FMetaHumanIdentityGate>& OutLedger, EMetaHumanIdentityGateStage InStage)
{
	FMetaHumanIdentityGate& Gate = OutLedger.AddDefaulted_GetRef();
	Gate.Stage = InStage;
	Gate.bSatisfied = true;
}

/** Adds a gate row describing a stage that is not yet satisfied. */
static void AddBlockedGate(TArray<FMetaHumanIdentityGate>& OutLedger, EMetaHumanIdentityGateStage InStage, bool bInCallerFixable, const FString& InBlockingReason, bool bInExternallyCosted = false)
{
	FMetaHumanIdentityGate& Gate = OutLedger.AddDefaulted_GetRef();
	Gate.Stage = InStage;
	Gate.bSatisfied = false;
	Gate.bCallerFixable = bInCallerFixable;
	Gate.BlockingReason = InBlockingReason;
	Gate.bExternallyCosted = bInExternallyCosted;
}

TArray<FMetaHumanIdentityGate> BuildGateLedger(UMetaHumanIdentity* InIdentity)
{
	TArray<FMetaHumanIdentityGate> Ledger;

	UMetaHumanIdentityFace* FacePart = IsValid(InIdentity) ? InIdentity->FindPartOfClass<UMetaHumanIdentityFace>() : nullptr;
	UMetaHumanIdentityPose* NeutralPose = FacePart != nullptr ? FacePart->FindPoseByType(EIdentityPoseType::Neutral) : nullptr;

	const bool bHasComponents = FacePart != nullptr && NeutralPose != nullptr && NeutralPose->IsCaptureDataValid();
	// A mesh-based pose's frames are camera views of the mesh, promoted with PromoteAndTrackCameraFrame.
	const bool bMeshBasedNeutral = bHasComponents && !Cast<UFootageCaptureData>(NeutralPose->GetCaptureData());
	if (bHasComponents)
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::Components);
	}
	else
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::Components, true,
			TEXT("The identity has no Face component with a neutral pose holding valid source data. Call CreateIdentityFromFootage, or CreateIdentityFromMesh for a mesh."));
	}

	const bool bHasTrackedNeutral = FacePart != nullptr && FacePart->HasValidPromotedFramesForPose(EIdentityPoseType::Neutral);
	// HasValidPromotedFramesForPose counts tracked frames only when one of them is the front view.
	const bool bTrackedNeutralLacksFrontView = !bHasTrackedNeutral && bHasComponents && Algo::AnyOf(NeutralPose->PromotedFrames, [](const UMetaHumanIdentityPromotedFrame* Frame)
	{
		return Frame && Frame->bUseToSolve && Frame->FrameContoursContainActiveData();
	});
	const TCHAR* NoFrontViewReason = bMeshBasedNeutral
		? TEXT("The neutral pose has tracked frames, but none is marked as the front view, which the solve needs. Call PromoteAndTrackCameraFrame with bIsFrontView true and a front view of the mesh, or mark a frame as the front view in the MetaHuman Identity asset editor.")
		: TEXT("The neutral pose has tracked frames, but none is marked as the front view, which the solve needs. Call PromoteAndTrackFrame with bIsFrontView true on another frame number supplied by the user, or mark a frame as the front view in the MetaHuman Identity asset editor.");
	if (bHasTrackedNeutral)
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::TrackedNeutral);
	}
	else if (!bHasComponents)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TrackedNeutral, true,
			TEXT("Blocked by Components. Call CreateIdentityFromFootage first, then PromoteAndTrackFrame; or CreateIdentityFromMesh, then PromoteAndTrackCameraFrame."));
	}
	else if (bTrackedNeutralLacksFrontView)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TrackedNeutral, true, NoFrontViewReason);
	}
	else if (bMeshBasedNeutral)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TrackedNeutral, true,
			TEXT("The neutral pose is mesh-based and has no promoted frame with valid tracked contour data. Call PromoteAndTrackCameraFrame with bIsFrontView true; pass {} as View for the automatic front view."));
	}
	else
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TrackedNeutral, true,
			TEXT("The neutral pose has no promoted frame with valid tracked contour data. Call PromoteAndTrackFrame with a frame number supplied by the user."));
	}

	const bool bIsConformed = FacePart != nullptr && FacePart->bIsConformed;
	if (bIsConformed)
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace);
	}
	else if (FacePart != nullptr && FacePart->CanConform())
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace, true,
			TEXT("The face is ready to be solved but has not been conformed yet. Call ConformIdentityFace."));
	}
	else if (bTrackedNeutralLacksFrontView)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace, true, FString(TEXT("Blocked by TrackedNeutral. ")) + NoFrontViewReason);
	}
	else if (!bHasTrackedNeutral && bMeshBasedNeutral)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace, true,
			TEXT("Blocked by TrackedNeutral. The face cannot be solved until the mesh-based neutral pose has tracked contour data. Call PromoteAndTrackCameraFrame with bIsFrontView true."));
	}
	else if (!bHasTrackedNeutral)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace, true,
			TEXT("Blocked by TrackedNeutral. The face cannot be solved until the neutral pose has tracked contour data. Call PromoteAndTrackFrame with a frame number supplied by the user."));
	}
	else
	{
		// The neutral pose has tracked frames, so name the first other condition CanConform checks that is not met, in
		// its order. Blaming TrackedNeutral here would contradict the satisfied TrackedNeutral row directly above it.
		const TCHAR* Reason = nullptr;
		if (FacePart == nullptr || FacePart->TemplateMeshComponent == nullptr || FacePart->TemplateMeshComponent->GetPoseHeadMesh(EIdentityPoseType::Neutral) == nullptr)
		{
			Reason = TEXT("The neutral pose has tracked contour data but the identity's template mesh has no neutral head. Re-create the identity, or inspect it in the MetaHuman Identity asset editor.");
		}
		else if (NeutralPose == nullptr || !NeutralPose->IsCaptureDataValid())
		{
			Reason = TEXT("The neutral pose's source data is no longer valid. See the Components gate, then re-create the identity with valid source data.");
		}
		else if (FacePart->DefaultSolver == nullptr || !FacePart->DefaultSolver->CanProcess())
		{
			Reason = TEXT("The Face's solver is missing or not fully configured. Set a valid Default Solver on the Face, then call ConformIdentityFace.");
		}
		else
		{
			Reason = TEXT("Eye fitting is on, but an eye curve it needs is inactive on the front view neutral frame. Reactivate the eye curves with SetMarkerCurveState, or turn off eye fitting on the neutral pose, then call ConformIdentityFace.");
		}
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::ConformedFace, true, Reason);
	}

	const bool bIsAutoRigged = FacePart != nullptr && FacePart->bIsAutoRigged;
	if (bIsAutoRigged)
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::AutoRigged);
	}
	else if (FacePart != nullptr && FacePart->CanSubmitToAutorigging())
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::AutoRigged, true,
			TEXT("The conformed face is ready for rig generation. Call GenerateIdentityRig."), true);
	}
	else if (!bIsConformed)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::AutoRigged, true,
			TEXT("Blocked by ConformedFace. The face must be conformed before a rig can be generated. Call ConformIdentityFace."), true);
	}
	else
	{
		// CanSubmitToAutorigging is bIsConformed AND the neutral pose's capture data still being valid, so a conformed face
		// can remain unsubmittable. Naming ConformedFace would contradict the satisfied ConformedFace row above.
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::AutoRigged, true,
			TEXT("The face is conformed but the neutral pose's source data is no longer valid, so the rig cannot be submitted. See the Components gate, then re-create the identity with valid source data."), true);
	}

	// Performance processing needs both: the predictive solvers, and the predictive solver without teeth.
	if (FacePart != nullptr && FacePart->HasPredictiveSolvers() && FacePart->HasPredictiveWithoutTeethSolver())
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::PerformanceReady);
	}
	else if (bIsAutoRigged)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::PerformanceReady, true,
			TEXT("The rig exists but its predictive solver data is missing or incomplete. Call PrepareIdentityForPerformance."));
	}
	else
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::PerformanceReady, true,
			TEXT("Blocked by AutoRigged. Predictive solver data requires a generated rig. Call GenerateIdentityRig."));
	}

	// What this gate actually proves is uncertain, and saying so is deliberate rather than an oversight. The DNA buffer is
	// written by autorigging as well as by FitTeeth, and FitTeeth copies the un-fitted combined DNA into it when it cannot
	// fit, so HasDNABuffer cannot tell a teeth-fitted rig from an unfitted one. The engine exposes no completion flag.
	// The gate therefore also requires the teeth pose to hold a frame that FitTeeth would actually use (the same
	// GetValidContourDataFramesFrontFirst set CanFitTeeth checks), and should be read as "teeth were plausibly fitted",
	// never as proof. Known residual: whenever teeth frames are tracked after the rig was generated (whether the teeth pose
	// was created upfront or added later), this reads as satisfied before FitIdentityTeeth has run.
	UMetaHumanIdentityPose* TeethPose = FacePart != nullptr ? FacePart->FindPoseByType(EIdentityPoseType::Teeth) : nullptr;
	const bool bHasTrackedTeeth = FacePart != nullptr && FacePart->HasValidPromotedFramesForPose(EIdentityPoseType::Teeth);

	if (FacePart != nullptr && FacePart->HasDNABuffer() && TeethPose != nullptr && bHasTrackedTeeth)
	{
		AddSatisfiedGate(Ledger, EMetaHumanIdentityGateStage::TeethReady);
	}
	else if (FacePart != nullptr && FacePart->CanFitTeeth())
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TeethReady, true,
			TEXT("Teeth can be fitted but final DNA including teeth does not exist yet. Call FitIdentityTeeth."));
	}
	else if (!bIsAutoRigged)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TeethReady, true,
			TEXT("Blocked by AutoRigged. Teeth fitting requires a generated rig. Call GenerateIdentityRig."));
	}
	else if (TeethPose == nullptr)
	{
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TeethReady, true,
			TEXT("The rig exists but this identity has no teeth pose, and teeth are optional. Call AddIdentityTeethPose to add one, then call PromoteAndTrackFrame with PoseType Teeth."));
	}
	else
	{
		FString Condition;
		FString Recovery;
		GetCannotFitTeethReason(FacePart, Condition, Recovery);
		AddBlockedGate(Ledger, EMetaHumanIdentityGateStage::TeethReady, true, Condition + TEXT(" ") + Recovery);
	}

	return Ledger;
}

FMetaHumanIdentityMutationResult MakeMutationResult(UMetaHumanIdentity* InIdentity, const FString& InAssetPath)
{
	FMetaHumanIdentityMutationResult Result;
	Result.Identity = InIdentity;
	Result.IdentityAssetPath = InAssetPath;
	Result.GateLedger = BuildGateLedger(InIdentity);
	return Result;
}

/**
 * Stable caller-facing name for an identity error code.
 *
 * The reflected enum name is used rather than the engine's own message text for the code, because that text is localized
 * and free to be reworded, which would silently change the error labels this toolset promises.
 */
FString GetIdentityErrorCodeName(EIdentityErrorCode InErrorCode)
{
	if (const UEnum* ErrorEnum = StaticEnum<EIdentityErrorCode>())
	{
		return ErrorEnum->GetNameStringByValue(static_cast<int64>(InErrorCode));
	}

	return FString::FromInt(static_cast<int32>(InErrorCode));
}


/**
 * True when an identity error code means the step actually failed.
 *
 * The engine reports its warning-only codes through the same return channel as real failures, so treating any non-None
 * code as fatal would reject a step that completed successfully.
 */
bool IsIdentityStepFailure(EIdentityErrorCode InErrorCode)
{
	return InErrorCode != EIdentityErrorCode::None && !IsIdentityErrorCodeWarningOnly(InErrorCode);
}


/** Warning text for a step that completed with a non-fatal code, or empty when the code is clean. */
FString MakeIdentityStepWarning(const FString& InStepDescription, EIdentityErrorCode InErrorCode)
{
	if (InErrorCode == EIdentityErrorCode::None)
	{
		return FString();
	}

	return FString::Printf(TEXT("%s completed with warning '%s'. The result was produced and is usable, so continue the pipeline."), *InStepDescription, *GetIdentityErrorCodeName(InErrorCode));
}


void GetCannotFitTeethReason(const UMetaHumanIdentityFace* InFace, FString& OutCondition, FString& OutRecovery)
{
	// In the order CanFitTeeth checks them.
	if (!InFace->HasCombinedDNABuffer())
	{
		OutCondition = TEXT("The identity has no generated rig.");
		OutRecovery = TEXT("Call GenerateIdentityRig first.");
	}
	else if (!InFace->DefaultSolver || !InFace->DefaultSolver->CanProcess())
	{
		OutCondition = TEXT("The Face's solver is missing or not fully configured.");
		OutRecovery = TEXT("Set a valid Default Solver on the Face, then retry.");
	}
	else if (!InFace->FindPoseByType(EIdentityPoseType::Teeth))
	{
		OutCondition = TEXT("The identity has no teeth pose.");
		OutRecovery = TEXT("Call AddIdentityTeethPose, then PromoteAndTrackFrame with PoseType Teeth and a frame that shows the teeth.");
	}
	else
	{
		OutCondition = TEXT("The teeth pose has no promoted frame with valid tracked contour data.");
		OutRecovery = TEXT("Call PromoteAndTrackFrame with PoseType Teeth and a frame that shows the teeth.");
	}
}
}
