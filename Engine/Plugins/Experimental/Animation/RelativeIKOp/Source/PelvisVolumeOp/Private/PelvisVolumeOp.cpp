// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PelvisVolumeOp.h"

#include "Retargeter/IKRetargetProcessor.h"
#include "Rig/IKRigDefinition.h"
#include "Components/SkeletalMeshComponent.h"

#if WITH_EDITOR
#include "PrimitiveDrawingUtils.h"
#include "IKRigDebugRendering.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(PelvisVolumeOp)

#define LOCTEXT_NAMESPACE "PelvisVolumeOp"

// =====================================================================
// One Euro Filter (local implementation — IKRig's is not DLL-exported)
// =====================================================================

double FPelvisVolumeOneEuroFilter::Update(
	double InValue,
	double InDeltaTime,
	const FPelvisVolumeOneEuroSettings& InSettings)
{
	auto LowPass = [](const double InPrev, const double InCurrent, const double InAlpha) -> double
	{
		return InAlpha * InCurrent + (1.0 - InAlpha) * InPrev;
	};

	if (bIsFirstRun)
	{
		PrevValue = PrevRawValue = InValue;
		PrevValueDerivative = 0.0;
		bIsFirstRun = false;
	}

	const double Dt = ClampDeltaTime(InDeltaTime);

	// Derivative of the signal
	const double Derivative = (InValue - PrevRawValue) / Dt;
	PrevRawValue = InValue;
	const double VelCutoff = ClampFreqToFramerate(InSettings.VelocityCutoffFrequency, Dt);
	const double LPDerivative = LowPass(PrevValueDerivative, Derivative, AlphaFromHz(Dt, VelCutoff));
	PrevValueDerivative = LPDerivative;

	// Adaptive cutoff based on signal speed
	const double BaseCutoff = ClampFreqToFramerate(InSettings.CutoffFrequency, Dt);
	const double Cutoff = BaseCutoff + InSettings.Responsiveness * FMath::Abs(LPDerivative);

	// Filter the signal
	const double Result = LowPass(PrevValue, InValue, AlphaFromHz(Dt, Cutoff));
	PrevValue = Result;
	return Result;
}

double FPelvisVolumeOneEuroFilter::AlphaFromHz(double InDeltaTime, double InFreqCutoffHz)
{
	const double OmegaDt = 2.0 * PI * InFreqCutoffHz * InDeltaTime;
	return OmegaDt / (1.0 + OmegaDt);
}

double FPelvisVolumeOneEuroFilter::ClampDeltaTime(double InDeltaTime)
{
	constexpr double MAX_DELTATIME = 1.0 / 15.0;
	constexpr double MIN_DELTATIME = 1.0 / 240.0;
	return FMath::Clamp(InDeltaTime, MIN_DELTATIME, MAX_DELTATIME);
}

double FPelvisVolumeOneEuroFilter::ClampFreqToFramerate(double InHz, double InDeltaTime)
{
	const double NyquistFreq = 0.5 / InDeltaTime;
	return FMath::Min(InHz, NyquistFreq * 0.95);
}

// =====================================================================
// Settings
// =====================================================================

const UClass* FIKRetargetPelvisVolumeOpSettings::GetControllerType() const
{
	return UIKRetargetPelvisVolumeController::StaticClass();
}

void FIKRetargetPelvisVolumeOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	// Do NOT copy bone references or array structs — they require reinitialization
	static const TArray<FName> PropertiesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, SourcePelvisBone),
		GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, TargetPelvisBone),
		GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, AuxiliaryBoneVolumes),
		GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, MatchOverride),
		GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, AirborneFootBones)};

	FIKRetargetOpBase::CopyStructProperties(
		FIKRetargetPelvisVolumeOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);

	// Per-entry copy of auxiliary bone volume settings (FloorConstraintOp pattern).
	// Match by TargetBone name, copy non-ReinitializeOnEdit properties (volumes, weight, enabled).
	const FIKRetargetPelvisVolumeOpSettings* NewSettings =
		static_cast<const FIKRetargetPelvisVolumeOpSettings*>(InSettingsToCopyFrom);

	static const TArray<FName> AuxPropertiesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FAuxiliaryBoneVolume, SourceBone),
		GET_MEMBER_NAME_CHECKED(FAuxiliaryBoneVolume, TargetBone),
		GET_MEMBER_NAME_CHECKED(FAuxiliaryBoneVolume, Label)};

	for (const FAuxiliaryBoneVolume& NewAux : NewSettings->AuxiliaryBoneVolumes)
	{
		for (FAuxiliaryBoneVolume& Aux : AuxiliaryBoneVolumes)
		{
			if (Aux.TargetBone.BoneName != NewAux.TargetBone.BoneName)
			{
				continue;
			}

			FIKRetargetOpBase::CopyStructProperties(
				FAuxiliaryBoneVolume::StaticStruct(),
				&NewAux,
				&Aux,
				AuxPropertiesToIgnore);
			break;
		}
	}

	// MatchOverride: bones are ReinitializeOnEdit (skipped above), but non-bone properties are runtime-editable.
	MatchOverride.Anchor = NewSettings->MatchOverride.Anchor;
	MatchOverride.DepthAnchor = NewSettings->MatchOverride.DepthAnchor;
	MatchOverride.DepthForwardAxis = NewSettings->MatchOverride.DepthForwardAxis;
	MatchOverride.DepthWeight = NewSettings->MatchOverride.DepthWeight;
	MatchOverride.LateralWeight = NewSettings->MatchOverride.LateralWeight;
	MatchOverride.bSuppressFloorClamp = NewSettings->MatchOverride.bSuppressFloorClamp;

}

#if WITH_EDITOR

USkeleton* FIKRetargetPelvisVolumeOpSettings::GetSkeleton(const FName InPropertyName)
{
	static const FName SourcePelvisName = GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, SourcePelvisBone);
	static const FName TargetPelvisName = GET_MEMBER_NAME_CHECKED(FIKRetargetPelvisVolumeOpSettings, TargetPelvisBone);
	static const FName SourceBoneName = GET_MEMBER_NAME_CHECKED(FAuxiliaryBoneVolume, SourceBone);

	if (InPropertyName == SourcePelvisName || InPropertyName == SourceBoneName)
	{
		return const_cast<USkeleton*>(SourceSkeletonAsset);
	}

	// TargetPelvisBone, TargetBone, and any other property — default to target skeleton
	return const_cast<USkeleton*>(TargetSkeletonAsset);
}

USkeleton* FAuxiliaryBoneVolume::GetSkeleton(const FName InPropertyName)
{
	static const FName SourceBoneName = GET_MEMBER_NAME_CHECKED(FAuxiliaryBoneVolume, SourceBone);

	if (InPropertyName == SourceBoneName)
	{
		return const_cast<USkeleton*>(SourceSkeletonAsset);
	}

	return const_cast<USkeleton*>(TargetSkeletonAsset);
}

USkeleton* FMatchOverride::GetSkeleton(const FName InPropertyName)
{
	static const FName SourceBoneName = GET_MEMBER_NAME_CHECKED(FMatchOverride, SourceBone);

	if (InPropertyName == SourceBoneName)
	{
		return const_cast<USkeleton*>(SourceSkeletonAsset);
	}

	return const_cast<USkeleton*>(TargetSkeletonAsset);
}

USkeleton* FAirborneFootBone::GetSkeleton(const FName InPropertyName)
{
	// All foot bones are source skeleton
	return const_cast<USkeleton*>(SourceSkeletonAsset);
}

void FIKRetargetPelvisVolumeOpSettings::AssignSkeletonAssets(const USkeleton* InSourceSkeleton, const USkeleton* InTargetSkeleton)
{
	FIKRetargetOpSettingsBase::AssignSkeletonAssets(InSourceSkeleton, InTargetSkeleton);
	for (FAuxiliaryBoneVolume& AuxVolume : AuxiliaryBoneVolumes)
	{
		AuxVolume.SourceSkeletonAsset = InSourceSkeleton;
		AuxVolume.TargetSkeletonAsset = InTargetSkeleton;
	}
	MatchOverride.SourceSkeletonAsset = InSourceSkeleton;
	MatchOverride.TargetSkeletonAsset = InTargetSkeleton;
	for (FAirborneFootBone& Foot : AirborneFootBones)
	{
		Foot.SourceSkeletonAsset = InSourceSkeleton;
		Foot.TargetSkeletonAsset = InTargetSkeleton;
	}
}
#endif

// =====================================================================
// Op — Initialization
// =====================================================================

bool FIKRetargetPelvisVolumeOp::Initialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	const FIKRetargetOpBase* InParentOp,
	FIKRigLogger& InLog)
{
	bIsInitialized = false;
	Reset();

	// Compute ground plane for rest-pose computations (always component space at init time)
	const FVector InitFloorNormal = Settings.GroundRotation.Quaternion().GetUpVector();
	const double InitPlaneOriginHeight = InitFloorNormal | FVector(Settings.GroundPosition);

	// Resolve source pelvis bone
	Source.BoneName = Settings.SourcePelvisBone.BoneName;
	Source.BoneIndex = InSourceSkeleton.FindBoneIndexByName(Source.BoneName);
	if (Source.BoneIndex == INDEX_NONE)
	{
		InLog.LogWarning(FText::Format(
			LOCTEXT("SourceBoneNotFound", "{0}: Source pelvis bone '{1}' not found."),
			FText::FromName(GetName()), FText::FromName(Source.BoneName)));
		return false;
	}

	// Cache source pelvis height for falloff percentage computation (plane-relative)
	const FTransform& SourceInitialTransform = InSourceSkeleton.RetargetPoses.GetGlobalRetargetPose()[Source.BoneIndex];
	Source.InitialHeight = (InitFloorNormal | SourceInitialTransform.GetTranslation()) - InitPlaneOriginHeight;
	if (FMath::Abs(Source.InitialHeight) < KINDA_SMALL_NUMBER)
	{
		InLog.LogWarning(FText::Format(
			LOCTEXT("SourcePelvisNearGround", "{0}: Source pelvis is at or below ground level. Falloff computation may produce unexpected results."),
			FText::FromName(GetName())));
	}

	// Resolve target pelvis bone
	Target.BoneName = Settings.TargetPelvisBone.BoneName;
	Target.BoneIndex = InTargetSkeleton.FindBoneIndexByName(Target.BoneName);
	if (Target.BoneIndex == INDEX_NONE)
	{
		InLog.LogWarning(FText::Format(
			LOCTEXT("TargetBoneNotFound", "{0}: Target pelvis bone '{1}' not found."),
			FText::FromName(GetName()), FText::FromName(Target.BoneName)));
		return false;
	}

	// Cache target pelvis height for height-ratio scaling (plane-relative)
	const FTransform& TargetInitialTransform = InTargetSkeleton.RetargetPoses.GetGlobalRetargetPose()[Target.BoneIndex];
	Target.InitialHeight = (InitFloorNormal | TargetInitialTransform.GetTranslation()) - InitPlaneOriginHeight;

	// Compute pelvis rest-pose support height ratio for proportional floor matching.
	{
		FVector Unused;

		const double SourceRestSupportHeight = ComputeSupportHeight(
			SourceInitialTransform, Settings.SourcePelvisVolume, Settings.PelvisShapeType, InitFloorNormal, Unused)
			- InitPlaneOriginHeight;

		const double TargetRestSupportHeight = ComputeSupportHeight(
			TargetInitialTransform, Settings.TargetPelvisVolume, Settings.PelvisShapeType, InitFloorNormal, Unused)
			- InitPlaneOriginHeight;

		if (FMath::Abs(SourceRestSupportHeight) > KINDA_SMALL_NUMBER)
		{
			Source.RestSupportHeightRatio = TargetRestSupportHeight / SourceRestSupportHeight;
		}
	}

	// Resolve auxiliary bone volumes (both source and target)
	AuxBoneStates.SetNum(Settings.AuxiliaryBoneVolumes.Num());
	for (int32 i = 0; i < Settings.AuxiliaryBoneVolumes.Num(); ++i)
	{
		const FAuxiliaryBoneVolume& AuxSettings = Settings.AuxiliaryBoneVolumes[i];
		FAuxBoneVolumeState& AuxState = AuxBoneStates[i];

		AuxState.SourceBoneIndex = INDEX_NONE;
		AuxState.TargetBoneIndex = INDEX_NONE;

		if (!AuxSettings.bEnabled)
		{
			continue;
		}

		// Resolve source bone
		if (!AuxSettings.SourceBone.BoneName.IsNone())
		{
			AuxState.SourceBoneIndex = InSourceSkeleton.FindBoneIndexByName(AuxSettings.SourceBone.BoneName);
			if (AuxState.SourceBoneIndex == INDEX_NONE)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("AuxSourceBoneNotFound", "{0}: Auxiliary source bone '{1}' not found on source skeleton."),
					FText::FromName(GetName()), FText::FromName(AuxSettings.SourceBone.BoneName)));
			}
		}

		// Resolve target bone
		if (!AuxSettings.TargetBone.BoneName.IsNone())
		{
			AuxState.TargetBoneIndex = InTargetSkeleton.FindBoneIndexByName(AuxSettings.TargetBone.BoneName);
			if (AuxState.TargetBoneIndex == INDEX_NONE)
			{
				InLog.LogWarning(FText::Format(
					LOCTEXT("AuxTargetBoneNotFound", "{0}: Auxiliary target bone '{1}' not found on target skeleton."),
					FText::FromName(GetName()), FText::FromName(AuxSettings.TargetBone.BoneName)));
			}
		}

		// Compute rest-pose support height ratio for proportional scaling.
		// Uses the actual volume support heights (accounting for shape and extents)
		// so that differently-sized characters get proportionally correct corrections.
		if (AuxState.SourceBoneIndex != INDEX_NONE && AuxState.TargetBoneIndex != INDEX_NONE)
		{
			FVector Unused;

			const double SourceRestHeight = ComputeSupportHeight(
				InSourceSkeleton.RetargetPoses.GetGlobalRetargetPose()[AuxState.SourceBoneIndex],
				AuxSettings.SourceVolume, AuxSettings.ShapeType, InitFloorNormal, Unused)
				- InitPlaneOriginHeight;

			const double TargetRestHeight = ComputeSupportHeight(
				InTargetSkeleton.RetargetPoses.GetGlobalRetargetPose()[AuxState.TargetBoneIndex],
				AuxSettings.TargetVolume, AuxSettings.ShapeType, InitFloorNormal, Unused)
				- InitPlaneOriginHeight;

			if (FMath::Abs(SourceRestHeight) > KINDA_SMALL_NUMBER)
			{
				AuxState.RestHeightRatio = TargetRestHeight / SourceRestHeight;
			}
		}
	}

	// Resolve Match Override bones and find volume sources independently
	MatchOverrideState = FMatchOverrideState();
	if (!Settings.MatchOverride.SourceBone.BoneName.IsNone() && !Settings.MatchOverride.TargetBone.BoneName.IsNone())
	{
		MatchOverrideState.SourceBoneIndex = InSourceSkeleton.FindBoneIndexByName(Settings.MatchOverride.SourceBone.BoneName);
		MatchOverrideState.TargetBoneIndex = InTargetSkeleton.FindBoneIndexByName(Settings.MatchOverride.TargetBone.BoneName);

		if (MatchOverrideState.SourceBoneIndex == INDEX_NONE)
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("OverrideSourceBoneNotFound", "{0}: Match Override source bone '{1}' not found."),
				FText::FromName(GetName()), FText::FromName(Settings.MatchOverride.SourceBone.BoneName)));
		}
		if (MatchOverrideState.TargetBoneIndex == INDEX_NONE)
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("OverrideTargetBoneNotFound", "{0}: Match Override target bone '{1}' not found."),
				FText::FromName(GetName()), FText::FromName(Settings.MatchOverride.TargetBone.BoneName)));
		}

		// Look up source and target volumes independently — supports cross-bone matching
		// (e.g. source=head target=pelvis uses head aux volumes for source, pelvis volumes for target)
		if (MatchOverrideState.SourceBoneIndex != INDEX_NONE && MatchOverrideState.TargetBoneIndex != INDEX_NONE)
		{
			// Source volume: check pelvis first, then search aux entries
			if (Settings.MatchOverride.SourceBone.BoneName == Settings.SourcePelvisBone.BoneName)
			{
				MatchOverrideState.bSourceUsePelvisVolume = true;
			}
			else
			{
				for (int32 i = 0; i < Settings.AuxiliaryBoneVolumes.Num(); ++i)
				{
					if (Settings.AuxiliaryBoneVolumes[i].SourceBone.BoneName == Settings.MatchOverride.SourceBone.BoneName)
					{
						MatchOverrideState.SourceAuxVolumeIndex = i;
						break;
					}
				}
				if (MatchOverrideState.SourceAuxVolumeIndex == INDEX_NONE)
				{
					InLog.LogWarning(FText::Format(
						LOCTEXT("OverrideNoSourceVolume", "{0}: Match Override source bone '{1}' has no matching Auxiliary Bone Volume or pelvis volume."),
						FText::FromName(GetName()), FText::FromName(Settings.MatchOverride.SourceBone.BoneName)));
				}
			}

			// Target volume: check pelvis first, then search aux entries
			if (Settings.MatchOverride.TargetBone.BoneName == Settings.TargetPelvisBone.BoneName)
			{
				MatchOverrideState.bTargetUsePelvisVolume = true;
			}
			else
			{
				for (int32 i = 0; i < Settings.AuxiliaryBoneVolumes.Num(); ++i)
				{
					if (Settings.AuxiliaryBoneVolumes[i].TargetBone.BoneName == Settings.MatchOverride.TargetBone.BoneName)
					{
						MatchOverrideState.TargetAuxVolumeIndex = i;
						break;
					}
				}
				if (MatchOverrideState.TargetAuxVolumeIndex == INDEX_NONE)
				{
					InLog.LogWarning(FText::Format(
						LOCTEXT("OverrideNoTargetVolume", "{0}: Match Override target bone '{1}' has no matching Auxiliary Bone Volume or pelvis volume."),
						FText::FromName(GetName()), FText::FromName(Settings.MatchOverride.TargetBone.BoneName)));
				}
			}
		}
	}

	// Resolve airborne foot bones (source skeleton)
	AirborneFootStates.SetNum(Settings.AirborneFootBones.Num());
	for (int32 i = 0; i < Settings.AirborneFootBones.Num(); ++i)
	{
		AirborneFootStates[i].BoneIndex = InSourceSkeleton.FindBoneIndexByName(
			Settings.AirborneFootBones[i].Bone.BoneName);
		if (AirborneFootStates[i].BoneIndex == INDEX_NONE && !Settings.AirborneFootBones[i].Bone.BoneName.IsNone())
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("AirborneFootBoneNotFound", "{0}: Airborne foot bone '{1}' not found on source skeleton."),
				FText::FromName(GetName()), FText::FromName(Settings.AirborneFootBones[i].Bone.BoneName)));
		}
	}

	CorrectionFilter.Reset();
	DepthCorrectionFilter.Reset();

	bIsInitialized = true;
	return true;
}

void FIKRetargetPelvisVolumeOp::Reset()
{
	Source = FPelvisVolumeSource();
	Target = FPelvisVolumeTarget();
	AuxBoneStates.Reset();
	MatchOverrideState = FMatchOverrideState();
	PrevSourceSupportHeight = 0.0;
	SustainedAirborneTime = 0.0;
	AirborneAlpha = 0.0;
	AirborneFootStates.Reset();
	CorrectionFilter.Reset();
	DepthCorrectionFilter.Reset();
}

// =====================================================================
// Op — Run
// =====================================================================

void FIKRetargetPelvisVolumeOp::Run(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	// Convert ground values to component space if needed
	FVector OriginalGroundPosition = FVector::ZeroVector;
	FRotator OriginalGroundRotation = FRotator::ZeroRotator;
	const bool bNeedsConversion = Settings.GroundPlaneSpace == EPelvisVolumeGroundSpace::WorldSpace;
	if (bNeedsConversion)
	{
		OriginalGroundPosition = Settings.GroundPosition;
		OriginalGroundRotation = Settings.GroundRotation;
		const FTransform InverseComponent = CachedTargetComponentTransform.Inverse();
		Settings.GroundPosition = InverseComponent.TransformPosition(OriginalGroundPosition);
		Settings.GroundRotation = (InverseComponent.GetRotation() * OriginalGroundRotation.Quaternion()).Rotator();
	}

	// Step 1: Read the already-retargeted pelvis from OutTargetGlobalPose.
	// PelvisMotionOp + FK Chains have already positioned this bone correctly.
	// We only apply a translation-only floor correction on top.
	FTransform NewPelvisTransform = OutTargetGlobalPose[Target.BoneIndex];
	const FVector CandidatePosition = NewPelvisTransform.GetTranslation();
	const FVector FloorNormal = Settings.GroundRotation.Quaternion().GetUpVector();
	const FVector PlanePoint = FVector(Settings.GroundPosition);
	const double PlaneOriginHeight = FloorNormal | PlanePoint;

	// Step 2: Compute source pelvis volume support height (plane-relative)
	FVector SourceSupportPoint;
	const double SourceSupportHeight = ComputeSupportHeight(
		InSourceGlobalPose[Source.BoneIndex],
		Settings.SourcePelvisVolume,
		Settings.PelvisShapeType,
		FloorNormal,
		SourceSupportPoint) - PlaneOriginHeight;

	// Step 3: Compute target pelvis volume support height (at candidate position, plane-relative)
	FVector TargetSupportPoint;
	const double TargetSupportHeight = ComputeSupportHeight(
		NewPelvisTransform,
		Settings.TargetPelvisVolume,
		Settings.PelvisShapeType,
		FloorNormal,
		TargetSupportPoint) - PlaneOriginHeight;

	// ------------------------------------------------------------------
	// Airborne detection (between Steps 3 and 4)
	// ------------------------------------------------------------------
	bool bVelocityMet = false;
	bool bFeetMet = false;
	if (Settings.bEnableAirborneCompensation)
	{
		// Channel 1: Velocity — source support height rising fast and high
		if (Settings.AirborneVelocityThreshold > UE_KINDA_SMALL_NUMBER)
		{
			const double ClampedDt = FMath::Clamp(InDeltaTime, 1.0/240.0, 1.0/15.0);
			const double Velocity = (SourceSupportHeight - PrevSourceSupportHeight) / ClampedDt;
			bVelocityMet = Velocity > Settings.AirborneVelocityThreshold
				&& SourceSupportHeight > Settings.AirborneHeightThreshold;
		}

		// Channel 2: Foot clearance — all specified feet above threshold
		if (AirborneFootStates.Num() > 0)
		{
			bFeetMet = true;
			for (const FAirborneFootState& FootState : AirborneFootStates)
			{
				if (FootState.BoneIndex == INDEX_NONE)
				{
					bFeetMet = false;
					break;
				}
				const double FootHeight = (FloorNormal | InSourceGlobalPose[FootState.BoneIndex].GetTranslation())
					- PlaneOriginHeight;
				if (FootHeight < Settings.AirborneFootHeightThreshold)
				{
					bFeetMet = false;
					break;
				}
			}
		}

		// Shared sustained time — accumulate when either channel active, reset when neither
		const bool bAnyConditionMet = bVelocityMet || bFeetMet;
		if (bAnyConditionMet)
		{
			SustainedAirborneTime += InDeltaTime;
		}
		else
		{
			SustainedAirborneTime = 0.0;
		}

		// Ramp alpha toward target (only trigger after sustained time)
		const bool bAirborneTriggered = bAnyConditionMet
			&& SustainedAirborneTime >= Settings.AirborneMinSustainedTime;
		const double TargetAlpha = bAirborneTriggered ? 1.0 : 0.0;
		const double MaxDelta = Settings.AirborneBlendSpeed * InDeltaTime;
		if (AirborneAlpha < TargetAlpha)
		{
			AirborneAlpha = FMath::Min(AirborneAlpha + MaxDelta, TargetAlpha);
		}
		else if (AirborneAlpha > TargetAlpha)
		{
			AirborneAlpha = FMath::Max(AirborneAlpha - MaxDelta, TargetAlpha);
		}

		PrevSourceSupportHeight = SourceSupportHeight;
	}
	else
	{
		AirborneAlpha = 0.0;
	}

	// Step 4: Compute falloff weight with orientation-adaptive distance
	// Percentage-based: convert fractions of source pelvis height to effective cm values.
	const double SourceInitialHeight = FMath::Abs(Source.InitialHeight);
	const double EffectiveFalloffOffset = Settings.HeightFalloffOffsetPercent * SourceInitialHeight;
	const double BaseFalloffDistance = Settings.HeightFalloffDistancePercent * SourceInitialHeight;

	// When the pelvis is inverted, extend the falloff range proportionally to the source
	// pelvis initial height. The initial pelvis height is the natural scale factor.
	const FVector SourceUp = InSourceGlobalPose[Source.BoneIndex].GetRotation().RotateVector(FVector::UpVector);
	const double UprightDot = FloorNormal | SourceUp; // +1 upright, -1 inverted
	const double InversionBlend = FMath::Clamp(0.5 - 0.5 * UprightDot, 0.0, 1.0);
	const double AdaptiveExtension = SourceInitialHeight * InversionBlend * Settings.AdaptiveFalloffAlpha;
	const double EffectiveFalloffDistance = BaseFalloffDistance + AdaptiveExtension;

	// Pre-compute source aux support heights — reused in Steps 4b, 7, and 9.
	// Each call involves FRotator→FQuat, quaternion multiply, 3 axis rotations, and sqrt (ellipsoid).
	// Caching avoids repeating this 3 times per aux bone per frame.
	struct FSourceAuxCache { double Height; FVector SupportPoint; };
	TArray<FSourceAuxCache, TInlineAllocator<4>> SourceAuxCache;
	SourceAuxCache.SetNum(AuxBoneStates.Num());
	for (int32 i = 0; i < AuxBoneStates.Num(); ++i)
	{
		const FAuxBoneVolumeState& AuxState = AuxBoneStates[i];
		const FAuxiliaryBoneVolume& AuxSettings = Settings.AuxiliaryBoneVolumes[i];
		if (!AuxSettings.bEnabled || AuxState.SourceBoneIndex == INDEX_NONE)
		{
			SourceAuxCache[i].Height = TNumericLimits<double>::Max();
			continue;
		}
		SourceAuxCache[i].Height = ComputeSupportHeight(
			InSourceGlobalPose[AuxState.SourceBoneIndex],
			AuxSettings.SourceVolume, AuxSettings.ShapeType, FloorNormal,
			SourceAuxCache[i].SupportPoint) - PlaneOriginHeight;
	}

	// Step 4b: Boost pelvis falloff from aux bones near the floor.
	// If any floor-contact volume (head, shoulder) is closer to the floor than the pelvis,
	// use its support height for the falloff — the character IS near the floor.
	double EffectiveFalloffInput = SourceSupportHeight;
	for (int32 i = 0; i < SourceAuxCache.Num(); ++i)
	{
		EffectiveFalloffInput = FMath::Min(EffectiveFalloffInput, SourceAuxCache[i].Height);
	}
	const double RawFalloffWeight = ComputeFalloffWeight(EffectiveFalloffInput, EffectiveFalloffOffset, EffectiveFalloffDistance);
	// Airborne drives MatchOverrideAlpha — when airborne, floor matching is replaced by anchor matching.
	const double EffectiveMatchOverrideAlpha = FMath::Max(Settings.MatchOverrideAlpha, AirborneAlpha);
	const double FalloffWeight = FMath::Max(RawFalloffWeight, EffectiveMatchOverrideAlpha);
	// Hard clamp scale: suppress floor penetration prevention when override/airborne is active.
	// Airborne always suppresses (you don't want floor clamps during jumps).
	// MatchOverride suppresses only when bSuppressFloorClamp is on (motorbike tilts, etc.).
	const double HardClampSuppress = Settings.MatchOverride.bSuppressFloorClamp
		? EffectiveMatchOverrideAlpha : AirborneAlpha;
	const double HardClampScale = 1.0 - HardClampSuppress;

	// Step 5: Apply floor volume matching correction
	FVector FinalPosition = CandidatePosition;
	if (FalloffWeight > UE_KINDA_SMALL_NUMBER && Settings.FloorMatchingWeight > UE_KINDA_SMALL_NUMBER)
	{
		// Match target support height to source support height.
		// HeightRatioScale blends between absolute cm (0) and proportional (1) using the
		// rest-pose volume support height ratio — prevents over-correction on disproportionate characters.
		// MatchOverrideAlpha blends toward absolute (0) — override matching is always absolute.
		const double EffectiveHeightRatioScale = FMath::Lerp(Settings.HeightRatioScale, 0.0, EffectiveMatchOverrideAlpha);
		const double PelvisHeightRatio = FMath::Lerp(1.0, Source.RestSupportHeightRatio, EffectiveHeightRatioScale);
		double CorrectionMagnitude = SourceSupportHeight * PelvisHeightRatio - TargetSupportHeight;

		// When override is active, matching should be floor-independent. Lerp the projection
		// normal from FloorNormal toward UpVector so the dynamic ground plane doesn't contaminate
		// anchor matching, depth/lateral axes, or correction direction.
		const FVector OverrideNormal = (EffectiveMatchOverrideAlpha > UE_KINDA_SMALL_NUMBER)
			? FMath::Lerp(FloorNormal, FVector::UpVector, EffectiveMatchOverrideAlpha).GetSafeNormal()
			: FloorNormal;
		const double OverridePlaneOriginHeight = OverrideNormal | PlanePoint;

		// Match Override: blend toward alternate bone anchor matching when active.
		// Source and target volumes are looked up independently — supports cross-bone matching
		// (e.g. head→pelvis: source volume from head aux entry, target from pelvis volumes).
		const bool bSourceVolumeValid = MatchOverrideState.bSourceUsePelvisVolume || MatchOverrideState.SourceAuxVolumeIndex != INDEX_NONE;
		const bool bTargetVolumeValid = MatchOverrideState.bTargetUsePelvisVolume || MatchOverrideState.TargetAuxVolumeIndex != INDEX_NONE;

		if (EffectiveMatchOverrideAlpha > UE_KINDA_SMALL_NUMBER && bSourceVolumeValid && bTargetVolumeValid)
		{
			// Resolve source volume
			const FPelvisVolumeShape& SrcVol = MatchOverrideState.bSourceUsePelvisVolume
				? Settings.SourcePelvisVolume
				: Settings.AuxiliaryBoneVolumes[MatchOverrideState.SourceAuxVolumeIndex].SourceVolume;
			const EPelvisVolumeShapeType SrcShapeType = MatchOverrideState.bSourceUsePelvisVolume
				? Settings.PelvisShapeType
				: Settings.AuxiliaryBoneVolumes[MatchOverrideState.SourceAuxVolumeIndex].ShapeType;

			// Resolve target volume
			const FPelvisVolumeShape& TgtVol = MatchOverrideState.bTargetUsePelvisVolume
				? Settings.TargetPelvisVolume
				: Settings.AuxiliaryBoneVolumes[MatchOverrideState.TargetAuxVolumeIndex].TargetVolume;
			const EPelvisVolumeShapeType TgtShapeType = MatchOverrideState.bTargetUsePelvisVolume
				? Settings.PelvisShapeType
				: Settings.AuxiliaryBoneVolumes[MatchOverrideState.TargetAuxVolumeIndex].ShapeType;

			const double OverrideSourceHeight = ComputeAnchorHeight(
				InSourceGlobalPose[MatchOverrideState.SourceBoneIndex],
				SrcVol, SrcShapeType,
				Settings.MatchOverride.Anchor, OverrideNormal) - OverridePlaneOriginHeight;

			const double OverrideTargetHeight = ComputeAnchorHeight(
				OutTargetGlobalPose[MatchOverrideState.TargetBoneIndex],
				TgtVol, TgtShapeType,
				Settings.MatchOverride.Anchor, OverrideNormal) - OverridePlaneOriginHeight;

			const double OverrideCorrection = OverrideSourceHeight - OverrideTargetHeight;
			CorrectionMagnitude = FMath::Lerp(CorrectionMagnitude, OverrideCorrection, EffectiveMatchOverrideAlpha);

			// Horizontal corrections (depth and lateral) share the depth axis computed from
			// the source override bone's DepthForwardAxis projected onto the override plane.
			const bool bNeedDepth = Settings.MatchOverride.DepthAnchor != EDepthAnchor::None
				&& Settings.MatchOverride.DepthWeight > UE_KINDA_SMALL_NUMBER;
			const bool bNeedLateral = Settings.MatchOverride.LateralWeight > UE_KINDA_SMALL_NUMBER;

			if (bNeedDepth || bNeedLateral)
			{
				// Compute depth axis from the source override bone's local axis, projected onto override plane
				const FQuat SrcBoneRot = InSourceGlobalPose[MatchOverrideState.SourceBoneIndex].GetRotation();
				FVector LocalForward;
				switch (Settings.MatchOverride.DepthForwardAxis)
				{
				case EAxis::X: LocalForward = FVector::ForwardVector; break;
				case EAxis::Y: LocalForward = FVector::RightVector; break;
				default:       LocalForward = FVector::UpVector; break;
				}
				FVector DepthAxis = SrcBoneRot.RotateVector(LocalForward);
				DepthAxis -= OverrideNormal * (OverrideNormal | DepthAxis); // project onto override plane
				const double DepthAxisLen = DepthAxis.Size();

				if (DepthAxisLen > UE_KINDA_SMALL_NUMBER)
				{
					DepthAxis /= DepthAxisLen;

					// Depth anchor: slide the target along the bone's forward axis so the target's
					// volume center aligns with the source volume's edge (Front/Back) or center.
					// Asymmetric: source uses the selected depth anchor, target uses its center.
					if (bNeedDepth)
					{
						EVolumeAnchor MappedAnchor;
						switch (Settings.MatchOverride.DepthAnchor)
						{
						case EDepthAnchor::Front:  MappedAnchor = EVolumeAnchor::Top;    break;
						case EDepthAnchor::Back:   MappedAnchor = EVolumeAnchor::Bottom; break;
						default:                   MappedAnchor = EVolumeAnchor::Center; break;
						}
						const double SourceDepth = ComputeAnchorHeight(
							InSourceGlobalPose[MatchOverrideState.SourceBoneIndex],
							SrcVol, SrcShapeType,
							MappedAnchor, DepthAxis);

						const double TargetDepth = ComputeAnchorHeight(
							OutTargetGlobalPose[MatchOverrideState.TargetBoneIndex],
							TgtVol, TgtShapeType,
							EVolumeAnchor::Center, DepthAxis);

						const double DepthCorrection = SourceDepth - TargetDepth;
						FinalPosition += DepthAxis * DepthCorrection * Settings.MatchOverride.DepthWeight
										 * FalloffWeight * Settings.FloorMatchingWeight;
					}

					// Lateral: match source bone center to target bone center on the axis
					// perpendicular to both floor normal and depth axis (side-to-side).
					if (bNeedLateral)
					{
						const FVector LateralAxis = FVector::CrossProduct(OverrideNormal, DepthAxis);
						// LateralAxis is already normalized (OverrideNormal and DepthAxis are orthonormal on the plane)

						const FVector SrcPos = InSourceGlobalPose[MatchOverrideState.SourceBoneIndex].GetTranslation();
						const FVector TgtPos = OutTargetGlobalPose[MatchOverrideState.TargetBoneIndex].GetTranslation();
						const double LateralCorrection = (LateralAxis | SrcPos) - (LateralAxis | TgtPos);

						FinalPosition += LateralAxis * LateralCorrection * Settings.MatchOverride.LateralWeight
										 * FalloffWeight * Settings.FloorMatchingWeight;
					}
				}
			}
		}

		FinalPosition += OverrideNormal * CorrectionMagnitude * FalloffWeight * Settings.FloorMatchingWeight;
	}

	// Steps 6 + 9 (pelvis and aux penetration prevention) are post-filter hard constraints.

	// Step 7: Auxiliary bone volume source/target matching
	// Same approach as pelvis: match the target aux bone's floor relationship to the source's.
	// Since we only apply a translation-only correction, aux bones are shifted by the same
	// floor correction vector. Their transforms are already FK-posed in OutTargetGlobalPose.
	const FVector PreAuxPosition = FinalPosition; // capture for debug draw
	const FVector FloorCorrectionSoFar = FinalPosition - CandidatePosition;

#if WITH_EDITOR
	TArray<FAuxBoneVolumeDebugEntry> AuxDebugEntries;
	AuxDebugEntries.Reserve(AuxBoneStates.Num());
#endif

	if (Settings.AuxiliaryVolumeWeight > UE_KINDA_SMALL_NUMBER && AuxBoneStates.Num() > 0)
	{
		double MaxPushUp = 0.0;    // largest upward correction (target too close to floor)
		double MaxPullDown = 0.0;  // largest downward correction (target too far from floor)

		for (int32 i = 0; i < AuxBoneStates.Num(); ++i)
		{
			const FAuxBoneVolumeState& AuxState = AuxBoneStates[i];
			const FAuxiliaryBoneVolume& AuxSettings = Settings.AuxiliaryBoneVolumes[i];

			if (!AuxSettings.bEnabled || AuxSettings.Weight < UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}

			// Need both source and target bones resolved
			if (AuxState.SourceBoneIndex == INDEX_NONE || AuxState.TargetBoneIndex == INDEX_NONE)
			{
				continue;
			}

			// Source aux support height (pre-computed, avoids redundant quaternion decomposition)
			const double SourceAuxSupportHeight = SourceAuxCache[i].Height;

			// Compute falloff from source aux bone floor proximity
			const double AuxFalloffWeight = ComputeFalloffWeight(SourceAuxSupportHeight, EffectiveFalloffOffset, EffectiveFalloffDistance);

			// Predict target aux bone position after floor correction.
			// Since correction is translation-only, shift the already-FK-posed bone by the same vector.
			FTransform TargetAuxTransform = OutTargetGlobalPose[AuxState.TargetBoneIndex];
			TargetAuxTransform.AddToTranslation(FloorCorrectionSoFar);

			FVector TargetAuxSupportPoint;
			const double TargetAuxSupportHeight = ComputeSupportHeight(
				TargetAuxTransform, AuxSettings.TargetVolume, AuxSettings.ShapeType, FloorNormal, TargetAuxSupportPoint)
				- PlaneOriginHeight;

#if WITH_EDITOR
			{
				FAuxBoneVolumeDebugEntry Entry;

				// Source debug data
				const FQuat SrcBoxRot = InSourceGlobalPose[AuxState.SourceBoneIndex].GetRotation() * AuxSettings.SourceVolume.LocalRotationOffset.Quaternion();
				Entry.SourceBoxCenter = InSourceGlobalPose[AuxState.SourceBoneIndex].TransformPosition(AuxSettings.SourceVolume.LocalCenterOffset);
				Entry.SourceBoxAxisX = SrcBoxRot.RotateVector(FVector::ForwardVector);
				Entry.SourceBoxAxisY = SrcBoxRot.RotateVector(FVector::RightVector);
				Entry.SourceBoxAxisZ = SrcBoxRot.RotateVector(FVector::UpVector);
				Entry.SourceHalfExtents = AuxSettings.SourceVolume.HalfExtents + FVector(AuxSettings.SourceVolume.Padding);
				Entry.SourceSupportPoint = SourceAuxCache[i].SupportPoint;
				Entry.SourceSupportHeight = SourceAuxSupportHeight;
				// Target debug data
				const FQuat TgtBoxRot = TargetAuxTransform.GetRotation() * AuxSettings.TargetVolume.LocalRotationOffset.Quaternion();
				Entry.TargetBoxCenter = TargetAuxTransform.TransformPosition(AuxSettings.TargetVolume.LocalCenterOffset);
				Entry.TargetBoxAxisX = TgtBoxRot.RotateVector(FVector::ForwardVector);
				Entry.TargetBoxAxisY = TgtBoxRot.RotateVector(FVector::RightVector);
				Entry.TargetBoxAxisZ = TgtBoxRot.RotateVector(FVector::UpVector);
				Entry.TargetHalfExtents = AuxSettings.TargetVolume.HalfExtents + FVector(AuxSettings.TargetVolume.Padding);
				Entry.TargetSupportPoint = TargetAuxSupportPoint;
				Entry.TargetSupportHeight = TargetAuxSupportHeight;
				Entry.ShapeType = AuxSettings.ShapeType;

				Entry.FalloffWeight = AuxFalloffWeight;
				Entry.bActive = AuxFalloffWeight > UE_KINDA_SMALL_NUMBER;
				Entry.CorrectionMagnitude = 0.0;
				AuxDebugEntries.Add(Entry);
			}
#endif

			double Correction = 0.0;

			if (AuxSettings.MatchingMode == EAuxVolumeMatchingMode::Deintersect)
			{
				// Deintersect is a hard constraint — handled entirely in Step 9 (post-filter).
				// No soft correction here; the filter would smooth a brief clip into lingering overshoot.
				// Debug data: compute what the correction would be for visualization only.
#if WITH_EDITOR
				const double AuxAllowedThreshold = FMath::Min(SourceAuxSupportHeight, 0.0);
				if (TargetAuxSupportHeight < AuxAllowedThreshold)
				{
					Correction = (AuxAllowedThreshold - TargetAuxSupportHeight) * AuxSettings.Weight;
				}
#endif
			}
			else if (AuxFalloffWeight > UE_KINDA_SMALL_NUMBER)
			{
				// MatchSource: match the source bone's floor relationship on the target.
				// HeightRatioScale blends between absolute cm (0) and proportional (1) using
				// the per-pair rest-pose ratio (computed from volume support heights in Initialize).
				// Bidirectional: positive = push up (target too close to floor),
				// negative = pull down (target too far, e.g. big head during handstand).
				// Step 9 post-filter deintersect guarantees no volume goes below floor.
				const double AuxHeightRatio = FMath::Lerp(1.0, AuxState.RestHeightRatio, Settings.HeightRatioScale);
				Correction = (SourceAuxSupportHeight * AuxHeightRatio - TargetAuxSupportHeight) * AuxSettings.Weight * AuxFalloffWeight;

				if (Correction > UE_KINDA_SMALL_NUMBER)
				{
					MaxPushUp = FMath::Max(MaxPushUp, Correction);
				}
				else if (Correction < -UE_KINDA_SMALL_NUMBER)
				{
					MaxPullDown = FMath::Max(MaxPullDown, -Correction);
				}
			}

#if WITH_EDITOR
			AuxDebugEntries.Last().CorrectionMagnitude = Correction;
			AuxDebugEntries.Last().bActive = FMath::Abs(Correction) > UE_KINDA_SMALL_NUMBER;
#endif
		}

		const double NetAuxCorrection = (MaxPushUp - MaxPullDown) * Settings.AuxiliaryVolumeWeight;
		if (FMath::Abs(NetAuxCorrection) > UE_KINDA_SMALL_NUMBER)
		{
			FinalPosition += FloorNormal * NetAuxCorrection;
		}
	}

	// Step 8: One Euro filter on the soft floor-correction delta.
	// Filters vertical and horizontal components independently. Hard constraints
	// (pelvis penetration in Step 6, aux deintersect in Step 9) run post-filter.
	if (Settings.bUseCorrectionFilter)
	{
		const FVector RawCorrection = FinalPosition - CandidatePosition;

		// Vertical component — existing filter
		const double VerticalDelta = RawCorrection | FloorNormal;
		const double FilteredVerticalDelta = CorrectionFilter.Update(VerticalDelta, InDeltaTime, Settings.CorrectionFilterSettings);

		// Horizontal component — separate filter (active only when depth correction present)
		const FVector HorizontalCorrection = RawCorrection - FloorNormal * VerticalDelta;
		const double HorizontalMag = HorizontalCorrection.Size();
		if (HorizontalMag > UE_KINDA_SMALL_NUMBER)
		{
			const FVector HorizontalDir = HorizontalCorrection / HorizontalMag;
			const double FilteredHorizontalMag = DepthCorrectionFilter.Update(HorizontalMag, InDeltaTime, Settings.CorrectionFilterSettings);
			FinalPosition = CandidatePosition + FloorNormal * FilteredVerticalDelta + HorizontalDir * FilteredHorizontalMag;
		}
		else
		{
			FinalPosition = CandidatePosition + FloorNormal * FilteredVerticalDelta;
		}
	}

	// Step 6: Prevent pelvis penetration — ensure target doesn't penetrate MORE than source.
	// Source-aware tolerance: allow the same floor penetration the source already has.
	// Post-filter hard constraint. Aux volumes are checked separately in Step 9.
	if (Settings.bPreventPenetration)
	{
		FTransform PenetrationCheckTransform = NewPelvisTransform;
		PenetrationCheckTransform.SetTranslation(FinalPosition);

		FVector PenCheckSupportPoint;
		const double FinalSupportHeight = ComputeSupportHeight(
			PenetrationCheckTransform,
			Settings.TargetPelvisVolume,
			Settings.PelvisShapeType,
			FloorNormal,
			PenCheckSupportPoint) - PlaneOriginHeight;

		// AllowedThreshold = how far below floor the source already is (0 if source is above floor).
		// Only correct the EXCESS penetration beyond what source has.
		const double AllowedThreshold = FMath::Min(SourceSupportHeight, 0.0);
		if (FinalSupportHeight < AllowedThreshold)
		{
			FinalPosition += FloorNormal * (AllowedThreshold - FinalSupportHeight) * HardClampScale;
		}
	}

	// Step 9: Post-filter aux deintersect — hard floor constraint for auxiliary volumes.
	// Runs after the filter so the filter can smooth MatchSource tracking noise
	// (lever arm amplification from pelvis rotation) without defeating the floor clamp.
	// Same source-aware tolerance as Step 6: allow the same penetration the source has.
	if (Settings.AuxiliaryVolumeWeight > UE_KINDA_SMALL_NUMBER && AuxBoneStates.Num() > 0)
	{
		const FVector PostFilterCorrection = FinalPosition - CandidatePosition;
		double MaxDeintersect = 0.0;

		for (int32 i = 0; i < AuxBoneStates.Num(); ++i)
		{
			const FAuxBoneVolumeState& AuxState = AuxBoneStates[i];
			const FAuxiliaryBoneVolume& AuxSettings = Settings.AuxiliaryBoneVolumes[i];

			if (!AuxSettings.bEnabled || AuxSettings.Weight < UE_KINDA_SMALL_NUMBER ||
				AuxState.SourceBoneIndex == INDEX_NONE || AuxState.TargetBoneIndex == INDEX_NONE)
			{
				continue;
			}

			// Source-aware tolerance: allow the same floor penetration the source aux already has.
			const double AuxAllowedThreshold = FMath::Min(SourceAuxCache[i].Height, 0.0);

			// Check target aux volume at the current post-filter position
			FTransform TargetAuxTransform = OutTargetGlobalPose[AuxState.TargetBoneIndex];
			TargetAuxTransform.AddToTranslation(PostFilterCorrection);

			FVector AuxSupportPoint;
			const double AuxSupportHeight = ComputeSupportHeight(
				TargetAuxTransform, AuxSettings.TargetVolume, AuxSettings.ShapeType, FloorNormal, AuxSupportPoint)
				- PlaneOriginHeight;

			if (AuxSupportHeight < AuxAllowedThreshold)
			{
				MaxDeintersect = FMath::Max(MaxDeintersect, (AuxAllowedThreshold - AuxSupportHeight) * AuxSettings.Weight);
			}
		}

		if (MaxDeintersect > UE_KINDA_SMALL_NUMBER)
		{
			FinalPosition += FloorNormal * MaxDeintersect * HardClampScale;
		}
	}

	NewPelvisTransform.SetTranslation(FinalPosition);

	// Record floor correction delta for downstream ops
	Target.FloorCorrectionDelta = FinalPosition - CandidatePosition;

	// Apply to skeleton and propagate to children
	FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();
	TargetSkeleton.SetGlobalTransformAndUpdateChildren(
		Target.BoneIndex, NewPelvisTransform, TargetSkeleton.OutputGlobalPose);

#if WITH_EDITOR
	{
		FScopeLock ScopeLock(&DebugDataMutex);

		DebugData.bValid = true;

		// Source volume data
		const FTransform& SourceTransform = InSourceGlobalPose[Source.BoneIndex];
		const FQuat SourceBoxRot = SourceTransform.GetRotation() * Settings.SourcePelvisVolume.LocalRotationOffset.Quaternion();
		DebugData.SourceBoxCenter = SourceTransform.TransformPosition(Settings.SourcePelvisVolume.LocalCenterOffset);
		DebugData.SourceBoxAxisX = SourceBoxRot.RotateVector(FVector::ForwardVector);
		DebugData.SourceBoxAxisY = SourceBoxRot.RotateVector(FVector::RightVector);
		DebugData.SourceBoxAxisZ = SourceBoxRot.RotateVector(FVector::UpVector);
		DebugData.SourceHalfExtents = Settings.SourcePelvisVolume.HalfExtents + FVector(Settings.SourcePelvisVolume.Padding);
		DebugData.SourceSupportPoint = SourceSupportPoint;

		// Target volume data (at candidate position, before correction)
		FTransform TargetDebugTransform = NewPelvisTransform;
		TargetDebugTransform.SetTranslation(CandidatePosition);
		const FQuat TargetBoxRot = TargetDebugTransform.GetRotation() * Settings.TargetPelvisVolume.LocalRotationOffset.Quaternion();
		DebugData.TargetBoxCenter = TargetDebugTransform.TransformPosition(Settings.TargetPelvisVolume.LocalCenterOffset);
		DebugData.TargetBoxAxisX = TargetBoxRot.RotateVector(FVector::ForwardVector);
		DebugData.TargetBoxAxisY = TargetBoxRot.RotateVector(FVector::RightVector);
		DebugData.TargetBoxAxisZ = TargetBoxRot.RotateVector(FVector::UpVector);
		DebugData.TargetHalfExtents = Settings.TargetPelvisVolume.HalfExtents + FVector(Settings.TargetPelvisVolume.Padding);
		DebugData.TargetSupportPoint = TargetSupportPoint;
		DebugData.ShapeType = Settings.PelvisShapeType;

		// Correction data
		DebugData.UncorrectedPelvisPos = CandidatePosition;
		DebugData.PreAuxPelvisPos = PreAuxPosition;
		DebugData.CorrectedPelvisPos = FinalPosition;
		DebugData.FalloffWeight = FalloffWeight;
		DebugData.SourceSupportHeight = SourceSupportHeight;
		DebugData.TargetSupportHeight = TargetSupportHeight;

		// Ground plane
		DebugData.PlaneNormal = FloorNormal;
		DebugData.PlanePoint = PlanePoint;

		// Airborne
		DebugData.AirborneAlpha = AirborneAlpha;
		DebugData.bAirborneEnabled = Settings.bEnableAirborneCompensation;
		DebugData.bVelocityMet = bVelocityMet;
		DebugData.bFeetMet = bFeetMet;
		DebugData.AirborneHeightThreshold = Settings.AirborneHeightThreshold;
		DebugData.AirborneFootHeightThreshold = Settings.AirborneFootHeightThreshold;

		DebugData.AirborneFootDebug.SetNum(AirborneFootStates.Num());
		for (int32 i = 0; i < AirborneFootStates.Num(); ++i)
		{
			FPelvisVolumeDebugData::FAirborneFootDebug& FootDebug = DebugData.AirborneFootDebug[i];
			if (AirborneFootStates[i].BoneIndex != INDEX_NONE)
			{
				FootDebug.Position = InSourceGlobalPose[AirborneFootStates[i].BoneIndex].GetTranslation();
				FootDebug.Height = (FloorNormal | FootDebug.Position) - PlaneOriginHeight;
				FootDebug.bAboveThreshold = FootDebug.Height >= Settings.AirborneFootHeightThreshold;
			}
			else
			{
				FootDebug.Position = FVector::ZeroVector;
				FootDebug.Height = 0.0;
				FootDebug.bAboveThreshold = false;
			}
		}

		// Auxiliary bone volume debug data
		DebugData.AuxEntries = MoveTemp(AuxDebugEntries);
	}
#endif

	// Restore original world-space values
	if (bNeedsConversion)
	{
		Settings.GroundPosition = OriginalGroundPosition;
		Settings.GroundRotation = OriginalGroundRotation;
	}
}

// =====================================================================
// Op — Volume Support Height Math
// =====================================================================

double FIKRetargetPelvisVolumeOp::ComputeSupportHeight(
	const FTransform& InPelvisTransform,
	const FPelvisVolumeShape& InVolume,
	EPelvisVolumeShapeType InShapeType,
	const FVector& InFloorNormal,
	FVector& OutSupportPoint,
	double* OutHalfSpan)
{
	// Build the oriented volume from the bone transform and volume settings
	const FVector Center = InPelvisTransform.TransformPosition(InVolume.LocalCenterOffset);
	const FQuat BoneRotation = InPelvisTransform.GetRotation();
	const FQuat VolumeRotation = InVolume.LocalRotationOffset.IsNearlyZero()
		? BoneRotation
		: BoneRotation * InVolume.LocalRotationOffset.Quaternion();

	const FVector AxisX = VolumeRotation.RotateVector(FVector::ForwardVector);
	const FVector AxisY = VolumeRotation.RotateVector(FVector::RightVector);
	const FVector AxisZ = VolumeRotation.RotateVector(FVector::UpVector);

	const FVector Extents = InVolume.HalfExtents + FVector(InVolume.Padding);

	// Per-axis projections onto the floor normal (shared by both shape paths)
	const double DotX = InFloorNormal | AxisX;
	const double DotY = InFloorNormal | AxisY;
	const double DotZ = InFloorNormal | AxisZ;
	const double ProjectedCenter = InFloorNormal | Center;

	double HalfSpan;
	double SupportHeight;

	if (InShapeType == EPelvisVolumeShapeType::Ellipsoid)
	{
		// Ellipsoid support function: h = dot(N, C) - sqrt(sum((e_i * dot(N, a_i))^2))
		// C-infinity smooth — no derivative discontinuities during rotation.
		const double TermX = Extents.X * DotX;
		const double TermY = Extents.Y * DotY;
		const double TermZ = Extents.Z * DotZ;
		HalfSpan = FMath::Sqrt(TermX * TermX + TermY * TermY + TermZ * TermZ);

		SupportHeight = ProjectedCenter - HalfSpan;

		// Support point: C - (e_x^2*d_x*a_x + e_y^2*d_y*a_y + e_z^2*d_z*a_z) / HalfSpan
		// This slides continuously along the ellipsoid surface (no corner jumping).
		if (HalfSpan > UE_KINDA_SMALL_NUMBER)
		{
			const FVector Gradient =
				AxisX * (Extents.X * TermX) +
				AxisY * (Extents.Y * TermY) +
				AxisZ * (Extents.Z * TermZ);
			OutSupportPoint = Center - Gradient / HalfSpan;
		}
		else
		{
			OutSupportPoint = Center;
		}
	}
	else
	{
		// Box (OBB) support function: h = dot(N, C) - sum(|dot(N, a_i)| * e_i)
		// C0-continuous but has derivative kinks at axis-perpendicular transitions.
		HalfSpan = FMath::Abs(DotX) * Extents.X + FMath::Abs(DotY) * Extents.Y + FMath::Abs(DotZ) * Extents.Z;

		SupportHeight = ProjectedCenter - HalfSpan;

		// Support point: lowest vertex of the OBB along N
		const FVector SupportOffset =
			AxisX * Extents.X * (DotX >= 0.0 ? -1.0 : 1.0) +
			AxisY * Extents.Y * (DotY >= 0.0 ? -1.0 : 1.0) +
			AxisZ * Extents.Z * (DotZ >= 0.0 ? -1.0 : 1.0);
		OutSupportPoint = Center + SupportOffset;
	}

	if (OutHalfSpan)
	{
		*OutHalfSpan = HalfSpan;
	}

	return SupportHeight;
}

double FIKRetargetPelvisVolumeOp::ComputeFalloffWeight(double InSourceSupportHeight, double InFalloffOffset, double InEffectiveFalloffDistance)
{
	// Match FloorConstraintOp falloff convention:
	// Below FalloffOffset: weight = 1.0 (fully match source)
	// FalloffOffset to FalloffOffset + EffectiveFalloffDistance: linear ramp to 0.0
	// Above: weight = 0.0 (no floor matching)
	const double FalloffStart = InFalloffOffset;
	const double FalloffEnd = FalloffStart + FMath::Max(0.1, InEffectiveFalloffDistance);

	if (InSourceSupportHeight <= FalloffStart)
	{
		return 1.0;
	}

	if (InSourceSupportHeight >= FalloffEnd)
	{
		return 0.0;
	}

	return 1.0 - (InSourceSupportHeight - FalloffStart) / (FalloffEnd - FalloffStart);
}

double FIKRetargetPelvisVolumeOp::ComputeAnchorHeight(
	const FTransform& InBoneTransform,
	const FPelvisVolumeShape& InVolume,
	EPelvisVolumeShapeType InShapeType,
	EVolumeAnchor InAnchor,
	const FVector& InFloorNormal)
{
	FVector SupportPoint;
	double HalfSpan;
	const double SupportHeight = ComputeSupportHeight(InBoneTransform, InVolume, InShapeType, InFloorNormal, SupportPoint, &HalfSpan);

	switch (InAnchor)
	{
	case EVolumeAnchor::Bottom:
		return SupportHeight;                     // lowest point on the volume
	case EVolumeAnchor::Top:
		return SupportHeight + 2.0 * HalfSpan;   // highest point on the volume
	case EVolumeAnchor::Center:
		return SupportHeight + HalfSpan;          // center of the volume
	}
	return SupportHeight;
}

// =====================================================================
// Op — Interface
// =====================================================================

FIKRetargetOpSettingsBase* FIKRetargetPelvisVolumeOp::GetSettings()
{
	return &Settings;
}

const UScriptStruct* FIKRetargetPelvisVolumeOp::GetSettingsType() const
{
	return FIKRetargetPelvisVolumeOpSettings::StaticStruct();
}

const UScriptStruct* FIKRetargetPelvisVolumeOp::GetType() const
{
	return FIKRetargetPelvisVolumeOp::StaticStruct();
}

void FIKRetargetPelvisVolumeOp::OnPlaybackReset()
{
	PrevSourceSupportHeight = 0.0;
	SustainedAirborneTime = 0.0;
	AirborneAlpha = 0.0;
	CorrectionFilter.Reset();
	DepthCorrectionFilter.Reset();
}

void FIKRetargetPelvisVolumeOp::CollectRetargetedBones(TSet<int32>& OutRetargetedBones) const
{
	if (Target.BoneIndex != INDEX_NONE)
	{
		OutRetargetedBones.Add(Target.BoneIndex);
	}
}

void FIKRetargetPelvisVolumeOp::OnAddedToStack(
	const UIKRetargeter* InRetargetAsset,
	const FIKRetargetOpBase* InParentOp)
{
	if (const UIKRigDefinition* SourceIKRig = InRetargetAsset->GetIKRig(ERetargetSourceOrTarget::Source))
	{
		Settings.SourcePelvisBone.BoneName = SourceIKRig->GetPelvis();
	}

	if (const UIKRigDefinition* TargetIKRig = InRetargetAsset->GetIKRig(ERetargetSourceOrTarget::Target))
	{
		Settings.TargetPelvisBone.BoneName = TargetIKRig->GetPelvis();
	}
}

void FIKRetargetPelvisVolumeOp::OnAssignIKRig(
	const ERetargetSourceOrTarget SourceOrTarget,
	const UIKRigDefinition* InIKRig,
	const FIKRetargetOpBase* InParentOp)
{
	if (!InIKRig)
	{
		return;
	}

	FName& PelvisNameSetting = (SourceOrTarget == ERetargetSourceOrTarget::Source)
		? Settings.SourcePelvisBone.BoneName
		: Settings.TargetPelvisBone.BoneName;

	PelvisNameSetting = InIKRig->GetPelvis();
}

void FIKRetargetPelvisVolumeOp::AnimGraphPreUpdateMainThread(
	USkeletalMeshComponent& SourceMeshComponent,
	USkeletalMeshComponent& TargetMeshComponent)
{
	CachedTargetComponentTransform = TargetMeshComponent.GetComponentTransform();
}

// =====================================================================
// Op — Public API
// =====================================================================

FVector FIKRetargetPelvisVolumeOp::GetFloorCorrectionDelta() const
{
	return Target.FloorCorrectionDelta;
}

FName FIKRetargetPelvisVolumeOp::GetPelvisBoneName(ERetargetSourceOrTarget SourceOrTarget) const
{
	if (!bIsInitialized)
	{
		return NAME_None;
	}
	return (SourceOrTarget == ERetargetSourceOrTarget::Source) ? Source.BoneName : Target.BoneName;
}

int32 FIKRetargetPelvisVolumeOp::GetPelvisBoneIndex(ERetargetSourceOrTarget SourceOrTarget) const
{
	return (SourceOrTarget == ERetargetSourceOrTarget::Source) ? Source.BoneIndex : Target.BoneIndex;
}

// =====================================================================
// Debug Drawing
// =====================================================================

#if WITH_EDITOR

FCriticalSection FIKRetargetPelvisVolumeOp::DebugDataMutex;

/** Draw an oriented volume wireframe — box or ellipsoid depending on shape type. */
static void DrawOrientedVolume(
	FPrimitiveDrawInterface* InPDI,
	const FVector& InCenter,
	const FVector& InAxisX, const FVector& InAxisY, const FVector& InAxisZ,
	const FVector& InHalfExtents,
	EPelvisVolumeShapeType InShapeType,
	const FLinearColor& InColor,
	uint8 InDepthPriority,
	float InThickness)
{
	if (InShapeType == EPelvisVolumeShapeType::Ellipsoid)
	{
		// Draw three elliptic rings (XY, XZ, YZ planes) via parametric line segments.
		constexpr int32 NumSegments = 32;
		constexpr double AngleStep = 2.0 * PI / NumSegments;

		auto DrawEllipseRing = [&](const FVector& InA, double InRadiusA, const FVector& InB, double InRadiusB)
		{
			FVector Prev = InCenter + InA * InRadiusA;
			for (int32 i = 1; i <= NumSegments; ++i)
			{
				const double Angle = i * AngleStep;
				const FVector Curr = InCenter + InA * (InRadiusA * FMath::Cos(Angle)) + InB * (InRadiusB * FMath::Sin(Angle));
				InPDI->DrawLine(Prev, Curr, InColor, InDepthPriority, InThickness);
				Prev = Curr;
			}
		};

		DrawEllipseRing(InAxisX, InHalfExtents.X, InAxisY, InHalfExtents.Y); // XY ring
		DrawEllipseRing(InAxisX, InHalfExtents.X, InAxisZ, InHalfExtents.Z); // XZ ring
		DrawEllipseRing(InAxisY, InHalfExtents.Y, InAxisZ, InHalfExtents.Z); // YZ ring
	}
	else
	{
		DrawOrientedWireBox(InPDI, InCenter, InAxisX, InAxisY, InAxisZ,
			InHalfExtents, InColor, InDepthPriority, InThickness);
	}
}

FText FIKRetargetPelvisVolumeOp::GetWarningMessage() const
{
	if (bIsInitialized)
	{
		return FText::Format(
			LOCTEXT("PelvisVolumeSuccess", "Running on {0}."),
			FText::FromName(Target.BoneName));
	}
	return FIKRetargetOpBase::GetWarningMessage();
}

void FIKRetargetPelvisVolumeOp::DebugDraw(
	FPrimitiveDrawInterface* InPDI,
	const FTransform& InSourceTransform,
	const FTransform& InComponentTransform,
	const double InComponentScale,
	const FIKRetargetDebugDrawState& InEditorState) const
{
	if (!Settings.bDebugDraw)
	{
		return;
	}

	FScopeLock ScopeLock(&DebugDataMutex);
	if (!DebugData.bValid)
	{
		return;
	}

	const float Thickness = static_cast<float>(Settings.DebugDrawThickness * 0.5);
	const float MarkerSize = static_cast<float>(Settings.DebugDrawSize * InComponentScale);

	// Shared target axes/extents (needed by both pre-correction and resolved draws)
	const FVector TargetAxisX = InComponentTransform.TransformVectorNoScale(DebugData.TargetBoxAxisX);
	const FVector TargetAxisY = InComponentTransform.TransformVectorNoScale(DebugData.TargetBoxAxisY);
	const FVector TargetAxisZ = InComponentTransform.TransformVectorNoScale(DebugData.TargetBoxAxisZ);
	const FVector TargetExtents = DebugData.TargetHalfExtents;
	const FVector TargetCenter = InComponentTransform.TransformPosition(DebugData.TargetBoxCenter);
	const FVector TargetSP = InComponentTransform.TransformPosition(DebugData.TargetSupportPoint);

	// --- Source volume box (green) ---
	if (Settings.bDebugDrawSourceVolume)
	{
		const FVector SourceCenter = InSourceTransform.TransformPosition(DebugData.SourceBoxCenter);
		const FVector SourceAxisX = InSourceTransform.TransformVectorNoScale(DebugData.SourceBoxAxisX);
		const FVector SourceAxisY = InSourceTransform.TransformVectorNoScale(DebugData.SourceBoxAxisY);
		const FVector SourceAxisZ = InSourceTransform.TransformVectorNoScale(DebugData.SourceBoxAxisZ);

		DrawOrientedVolume(InPDI, SourceCenter, SourceAxisX, SourceAxisY, SourceAxisZ,
			DebugData.SourceHalfExtents, DebugData.ShapeType, FLinearColor::Green, SDPG_Foreground, Thickness);

		const FVector SourceSP = InSourceTransform.TransformPosition(DebugData.SourceSupportPoint);
		DrawWireDiamond(InPDI, FTransform(SourceSP).ToMatrixNoScale(), MarkerSize, FLinearColor::Green, SDPG_Foreground, Thickness);
	}

	// --- Target volume box (cyan, pre-correction) ---
	if (Settings.bDebugDrawTargetVolume)
	{
		const FLinearColor TargetColor(0.0f, 0.8f, 0.8f);

		DrawOrientedVolume(InPDI, TargetCenter, TargetAxisX, TargetAxisY, TargetAxisZ,
			TargetExtents, DebugData.ShapeType, TargetColor, SDPG_Foreground, Thickness);

		DrawWireDiamond(InPDI, FTransform(TargetSP).ToMatrixNoScale(), MarkerSize, TargetColor, SDPG_Foreground, Thickness);
	}

	// --- Resolved target volume box (white, post-correction) ---
	if (Settings.bDebugDrawResolvedVolume)
	{
		const FVector CorrectionWorld = InComponentTransform.TransformVector(
			DebugData.CorrectedPelvisPos - DebugData.UncorrectedPelvisPos);
		const FVector ResolvedCenter = TargetCenter + CorrectionWorld;
		const FVector ResolvedSP = TargetSP + CorrectionWorld;
		const FLinearColor ResolvedColor(0.9f, 0.9f, 1.0f, 0.6f);

		DrawOrientedVolume(InPDI, ResolvedCenter, TargetAxisX, TargetAxisY, TargetAxisZ,
			TargetExtents, DebugData.ShapeType, ResolvedColor, SDPG_Foreground, Thickness);

		DrawWireDiamond(InPDI, FTransform(ResolvedSP).ToMatrixNoScale(), MarkerSize * 0.8f, ResolvedColor, SDPG_Foreground, Thickness);
	}

	// --- Floor plane indicator ---
	if (Settings.bDebugDrawFloorPlane)
	{
		const FVector& PlaneNormal = DebugData.PlaneNormal;
		const FVector& PlanePointCS = DebugData.PlanePoint;

		// Project corrected pelvis onto the ground plane for centering
		const FVector PelvisPos = DebugData.CorrectedPelvisPos;
		const double PelvisDist = FVector::DotProduct(PlaneNormal, PelvisPos - PlanePointCS);
		const FVector PelvisOnPlane = PelvisPos - PlaneNormal * PelvisDist;

		// Compute plane-local axes from the ground rotation
		const FQuat PlaneQuat = Settings.GroundRotation.Quaternion();
		const FVector PlaneForward = InComponentTransform.TransformVectorNoScale(PlaneQuat.GetForwardVector());
		const FVector PlaneRight = InComponentTransform.TransformVectorNoScale(PlaneQuat.GetRightVector());
		const FVector PlaneCenter = InComponentTransform.TransformPosition(PelvisOnPlane);

		const double HalfSize = Settings.GroundPlaneSize * 0.5 * InComponentScale;

		// Draw quad
		const FVector C0 = PlaneCenter + (-PlaneForward - PlaneRight) * HalfSize;
		const FVector C1 = PlaneCenter + ( PlaneForward - PlaneRight) * HalfSize;
		const FVector C2 = PlaneCenter + ( PlaneForward + PlaneRight) * HalfSize;
		const FVector C3 = PlaneCenter + (-PlaneForward + PlaneRight) * HalfSize;

		static const FLinearColor PlaneColor(0.3f, 0.3f, 0.3f, 0.5f);
		InPDI->DrawLine(C0, C1, PlaneColor, SDPG_World, Thickness * 0.5f);
		InPDI->DrawLine(C1, C2, PlaneColor, SDPG_World, Thickness * 0.5f);
		InPDI->DrawLine(C2, C3, PlaneColor, SDPG_World, Thickness * 0.5f);
		InPDI->DrawLine(C3, C0, PlaneColor, SDPG_World, Thickness * 0.5f);
		// Cross lines
		InPDI->DrawLine(C0, C2, PlaneColor, SDPG_World, Thickness * 0.3f);
		InPDI->DrawLine(C1, C3, PlaneColor, SDPG_World, Thickness * 0.3f);
		// Plane normal indicator
		const FVector NormalBase = PlaneCenter;
		const FVector NormalTip = PlaneCenter + InComponentTransform.TransformVectorNoScale(PlaneNormal) * HalfSize * 0.3;
		InPDI->DrawLine(NormalBase, NormalTip, FLinearColor::Blue, SDPG_World, Thickness);
	}

	// --- Correction vector ---
	if (Settings.bDebugDrawCorrection)
	{
		const FVector From = InComponentTransform.TransformPosition(DebugData.UncorrectedPelvisPos);
		const FVector To = InComponentTransform.TransformPosition(DebugData.CorrectedPelvisPos);

		if (!From.Equals(To, 0.01))
		{
			// Color based on falloff weight: green = inactive, red = fully active
			const FLinearColor CorrectionColor = FLinearColor::LerpUsingHSV(
				FLinearColor::Green, FLinearColor::Red, static_cast<float>(DebugData.FalloffWeight));

			InPDI->DrawLine(From, To, CorrectionColor, SDPG_Foreground, Thickness * 2.0f);

			// Arrowhead
			DrawWireDiamond(InPDI, FTransform(To).ToMatrixNoScale(), MarkerSize * 0.5f, CorrectionColor, SDPG_Foreground, Thickness);
		}

		// Pelvis position markers
		IKRigDebugRendering::DrawWireCube(InPDI, FTransform(From), FLinearColor(0.5f, 0.5f, 0.5f), MarkerSize * 0.3f, MarkerSize * 0.3f);
		IKRigDebugRendering::DrawWireCube(InPDI, FTransform(To), FLinearColor::Yellow, MarkerSize * 0.3f, MarkerSize * 0.3f);
	}

	// --- Auxiliary bone volumes (source / target / resolved) ---
	{
		const FLinearColor AuxSourceColor(0.4f, 0.9f, 0.4f); // light green
		const FLinearColor AuxActiveColor(1.0f, 0.5f, 0.0f);  // orange (active/correcting)
		const FLinearColor AuxInactiveColor(0.5f, 0.5f, 0.5f, 0.4f); // gray (falloff=0)
		const FLinearColor AuxResolvedColor(0.9f, 0.9f, 1.0f, 0.6f); // light white/ghost

		for (const FAuxBoneVolumeDebugEntry& AuxEntry : DebugData.AuxEntries)
		{
			// --- Source aux volume (light green) ---
			if (Settings.bDebugDrawAuxSourceVolumes)
			{
				const FVector SrcCenter = InSourceTransform.TransformPosition(AuxEntry.SourceBoxCenter);
				const FVector SrcAxisX = InSourceTransform.TransformVectorNoScale(AuxEntry.SourceBoxAxisX);
				const FVector SrcAxisY = InSourceTransform.TransformVectorNoScale(AuxEntry.SourceBoxAxisY);
				const FVector SrcAxisZ = InSourceTransform.TransformVectorNoScale(AuxEntry.SourceBoxAxisZ);

				DrawOrientedVolume(InPDI, SrcCenter, SrcAxisX, SrcAxisY, SrcAxisZ,
					AuxEntry.SourceHalfExtents, AuxEntry.ShapeType, AuxSourceColor, SDPG_Foreground, Thickness * 0.75f);

				const FVector SrcSP = InSourceTransform.TransformPosition(AuxEntry.SourceSupportPoint);
				DrawWireDiamond(InPDI, FTransform(SrcSP).ToMatrixNoScale(), MarkerSize * 0.6f, AuxSourceColor, SDPG_Foreground, Thickness * 0.75f);
			}

			// Target axes (shared by target and resolved draws)
			const FVector TgtCenter = InComponentTransform.TransformPosition(AuxEntry.TargetBoxCenter);
			const FVector TgtAxisX = InComponentTransform.TransformVectorNoScale(AuxEntry.TargetBoxAxisX);
			const FVector TgtAxisY = InComponentTransform.TransformVectorNoScale(AuxEntry.TargetBoxAxisY);
			const FVector TgtAxisZ = InComponentTransform.TransformVectorNoScale(AuxEntry.TargetBoxAxisZ);
			const FVector TgtSP = InComponentTransform.TransformPosition(AuxEntry.TargetSupportPoint);

			// --- Target aux volume pre-correction (orange=active, gray=inactive) ---
			if (Settings.bDebugDrawAuxTargetVolumes)
			{
				const FLinearColor& TgtColor = AuxEntry.bActive ? AuxActiveColor : AuxInactiveColor;

				DrawOrientedVolume(InPDI, TgtCenter, TgtAxisX, TgtAxisY, TgtAxisZ,
					AuxEntry.TargetHalfExtents, AuxEntry.ShapeType, TgtColor, SDPG_Foreground, Thickness * 0.75f);

				DrawWireDiamond(InPDI, FTransform(TgtSP).ToMatrixNoScale(), MarkerSize * 0.6f, TgtColor, SDPG_Foreground, Thickness * 0.75f);
			}

			// --- Resolved aux volume post-correction (always drawn, color indicates state) ---
			if (Settings.bDebugDrawAuxResolvedVolumes)
			{
				// Target position already includes pelvis correction. The aux correction
				// is the additional delta from pre-aux to final pelvis position.
				const FVector AuxCorrectionWorld = InComponentTransform.TransformVector(
					DebugData.CorrectedPelvisPos - DebugData.PreAuxPelvisPos);
				const FVector ResolvedCenter = TgtCenter + AuxCorrectionWorld;
				const FVector ResolvedSP = TgtSP + AuxCorrectionWorld;

				// Bright when active (correction applied), dim when inactive (no correction)
				const FLinearColor ResolvedColor = AuxEntry.bActive
					? AuxResolvedColor                              // light white (0.9, 0.9, 1.0, 0.6)
					: FLinearColor(0.5f, 0.5f, 0.5f, 0.3f);       // dim gray

				DrawOrientedVolume(InPDI, ResolvedCenter, TgtAxisX, TgtAxisY, TgtAxisZ,
					AuxEntry.TargetHalfExtents, AuxEntry.ShapeType, ResolvedColor, SDPG_Foreground, Thickness * 0.75f);

				DrawWireDiamond(InPDI, FTransform(ResolvedSP).ToMatrixNoScale(), MarkerSize * 0.5f, ResolvedColor, SDPG_Foreground, Thickness * 0.75f);
			}
		}
	}

	// --- Airborne compensation state ---
	if (Settings.bDebugDrawAirborne && DebugData.bAirborneEnabled)
	{
		// Foot bone markers (source skeleton)
		for (const FPelvisVolumeDebugData::FAirborneFootDebug& FootDebug : DebugData.AirborneFootDebug)
		{
			const FVector FootPos = InSourceTransform.TransformPosition(FootDebug.Position);
			const FLinearColor FootColor = FootDebug.bAboveThreshold
				? FLinearColor::Green : FLinearColor::Red;

			// Foot bone diamond
			DrawWireDiamond(InPDI, FTransform(FootPos).ToMatrixNoScale(),
				MarkerSize * 0.5f, FootColor, SDPG_Foreground, Thickness);

			// Vertical line from foot down to floor plane
			const FVector PlaneNormalWS = InSourceTransform.TransformVectorNoScale(DebugData.PlaneNormal);
			const FVector FloorPoint = FootPos - PlaneNormalWS * FootDebug.Height * InComponentScale;
			DrawDashedLine(InPDI, FootPos, FloorPoint, FootColor, MarkerSize * 0.5f, SDPG_Foreground);
		}

		// Foot height threshold indicator — horizontal dashed line at threshold height
		if (DebugData.AirborneFootDebug.Num() > 0)
		{
			const FVector PlaneNormalWS = InSourceTransform.TransformVectorNoScale(DebugData.PlaneNormal);
			const FVector FloorPointWS = InSourceTransform.TransformPosition(DebugData.PlanePoint);
			const FVector ThresholdCenter = FloorPointWS + PlaneNormalWS * DebugData.AirborneFootHeightThreshold * InComponentScale;

			// Short horizontal line perpendicular to the plane normal
			FVector PlaneRight = FVector::CrossProduct(PlaneNormalWS, FVector::ForwardVector);
			if (PlaneRight.IsNearlyZero())
			{
				PlaneRight = FVector::CrossProduct(PlaneNormalWS, FVector::RightVector);
			}
			PlaneRight.Normalize();
			const double LineHalf = MarkerSize * 2.0;
			const FLinearColor ThresholdColor(0.8f, 0.8f, 0.2f, 0.6f); // dim yellow
			DrawDashedLine(InPDI,
				ThresholdCenter - PlaneRight * LineHalf,
				ThresholdCenter + PlaneRight * LineHalf,
				ThresholdColor, MarkerSize * 0.3f, SDPG_Foreground);
		}

		// AirborneAlpha state indicator — at corrected pelvis position
		{
			const FVector PelvisPos = InComponentTransform.TransformPosition(DebugData.CorrectedPelvisPos);

			// Color: gray (grounded) -> magenta (airborne)
			const float Alpha = static_cast<float>(DebugData.AirborneAlpha);
			const FLinearColor GroundedColor(0.4f, 0.4f, 0.4f);
			const FLinearColor AirborneColor(1.0f, 0.0f, 1.0f); // magenta
			const FLinearColor StateColor = FLinearColor::LerpUsingHSV(GroundedColor, AirborneColor, Alpha);

			// Size scales with alpha: small at 0, full at 1
			const float StateSize = MarkerSize * FMath::Lerp(0.3f, 1.0f, Alpha);
			DrawWireDiamond(InPDI, FTransform(PelvisPos).ToMatrixNoScale(),
				StateSize, StateColor, SDPG_Foreground, Thickness * 1.5f);

			// Channel indicators — small lines showing which channel(s) triggered
			const FVector Up = InComponentTransform.TransformVectorNoScale(DebugData.PlaneNormal);
			const double IndicatorLen = MarkerSize * 0.8;

			if (DebugData.bVelocityMet)
			{
				// Up-arrow above the marker (velocity = upward motion)
				const FVector ArrowBase = PelvisPos + Up * StateSize;
				const FVector ArrowTip = ArrowBase + Up * IndicatorLen;
				InPDI->DrawLine(ArrowBase, ArrowTip, StateColor, SDPG_Foreground, Thickness);
			}

			if (DebugData.bFeetMet)
			{
				// Horizontal tick below the marker (feet = grounded reference)
				const FVector TickCenter = PelvisPos - Up * StateSize;
				FVector Right = FVector::CrossProduct(Up, FVector::ForwardVector);
				if (Right.IsNearlyZero())
				{
					Right = FVector::CrossProduct(Up, FVector::RightVector);
				}
				Right.Normalize();
				InPDI->DrawLine(TickCenter - Right * IndicatorLen * 0.5,
					TickCenter + Right * IndicatorLen * 0.5,
					StateColor, SDPG_Foreground, Thickness);
			}
		}
	}

}

#endif // WITH_EDITOR

// =====================================================================
// Scripting Controller
// =====================================================================

FIKRetargetPelvisVolumeOpSettings* UIKRetargetPelvisVolumeController::GetPelvisVolumeOpSettings() const
{
	return reinterpret_cast<FIKRetargetPelvisVolumeOpSettings*>(OpSettingsToControl);
}

FIKRetargetPelvisVolumeOpSettings UIKRetargetPelvisVolumeController::GetSettings()
{
	if (!HasOpSettings(TEXT("GetSettings")))
	{
		return {};
	}
	return *GetPelvisVolumeOpSettings();
}

void UIKRetargetPelvisVolumeController::SetSettings(FIKRetargetPelvisVolumeOpSettings InSettings)
{
	if (!HasOpSettings(TEXT("SetSettings")))
	{
		return;
	}
	ApplySettings(TEXT("SetSettings"), FIKRetargetPelvisVolumeOpSettings::StaticStruct(), InSettings);
}

void UIKRetargetPelvisVolumeController::SetSourcePelvisBone(FName InSourcePelvisBone)
{
	if (!HasOpSettings(TEXT("SetSourcePelvisBone")))
	{
		return;
	}
	ModifyOwningRetargeter();
	GetPelvisVolumeOpSettings()->SourcePelvisBone.BoneName = InSourcePelvisBone;
}

FName UIKRetargetPelvisVolumeController::GetSourcePelvisBone()
{
	if (!HasOpSettings(TEXT("GetSourcePelvisBone")))
	{
		return {};
	}
	return GetPelvisVolumeOpSettings()->SourcePelvisBone.BoneName;
}

void UIKRetargetPelvisVolumeController::SetTargetPelvisBone(FName InTargetPelvisBone)
{
	if (!HasOpSettings(TEXT("SetTargetPelvisBone")))
	{
		return;
	}
	ModifyOwningRetargeter();
	GetPelvisVolumeOpSettings()->TargetPelvisBone.BoneName = InTargetPelvisBone;
}

FName UIKRetargetPelvisVolumeController::GetTargetPelvisBone()
{
	if (!HasOpSettings(TEXT("GetTargetPelvisBone")))
	{
		return {};
	}
	return GetPelvisVolumeOpSettings()->TargetPelvisBone.BoneName;
}

void UIKRetargetPelvisVolumeController::SetMatchOverrideAlpha(double InAlpha)
{
	if (!HasOpSettings(TEXT("SetMatchOverrideAlpha")))
	{
		return;
	}
	ModifyOwningRetargeter();
	GetPelvisVolumeOpSettings()->MatchOverrideAlpha = FMath::Clamp(InAlpha, 0.0, 1.0);
}

double UIKRetargetPelvisVolumeController::GetMatchOverrideAlpha()
{
	if (!HasOpSettings(TEXT("GetMatchOverrideAlpha")))
	{
		return {};
	}
	return GetPelvisVolumeOpSettings()->MatchOverrideAlpha;
}

#undef LOCTEXT_NAMESPACE
