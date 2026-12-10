// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Animation/BoneReference.h"
#include "Math/Vector.h"
#include "Math/Rotator.h"
#include "Retargeter/IKRetargetOps.h"

#include "PelvisVolumeOp.generated.h"

#define UE_API PELVISVOLUMEOP_API

#define LOCTEXT_NAMESPACE "PelvisVolumeOp"

class USkeletalMeshComponent;

/**
 * Settings for the One Euro adaptive low-pass filter.
 * Local copy — FOneEuroFilterSettings in IKRig is not DLL-exported.
 */
USTRUCT(BlueprintType)
struct FPelvisVolumeOneEuroSettings
{
	GENERATED_BODY()

	/** How quickly the filter reacts to fast motion. Higher = snappier tracking of
	 *  intentional movement, lower = smoother but laggier. Default (1.0): balanced.
	 *  Low (0.1-0.3): very smooth, noticeable lag on fast transitions.
	 *  High (3.0-5.0): near-instant response, less jitter suppression. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter",
		meta = (ClampMin = "0.01", UIMin = "0.01", UIMax = "10.0"))
	double Responsiveness = 1.0;

	/** Smoothing amount when the correction is nearly still (Hz). Higher = less smoothing
	 *  at rest, lower = more jitter suppression. Default (2.5): moderate smoothing.
	 *  Low (0.5-1.0): heavy smoothing, very stable but sluggish.
	 *  High (5.0-10.0): minimal smoothing, fast but more noise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter",
		meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "30.0"))
	double CutoffFrequency = 2.5;

	/** Smoothing on the speed estimate itself (Hz). Lower = stabler speed tracking
	 *  (less pumping on quick reversals), higher = faster speed response.
	 *  Default (15.0): good for most animations. Rarely needs adjustment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "One Euro Filter",
		meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "60.0"))
	double VelocityCutoffFrequency = 15.0;
};

/** Velocity-adaptive scalar filter (One Euro method). Local implementation — IKRig's is not exported. */
struct FPelvisVolumeOneEuroFilter
{
	double Update(double InValue, double InDeltaTime, const FPelvisVolumeOneEuroSettings& InSettings);
	void Reset() { bIsFirstRun = true; }

private:
	static double AlphaFromHz(double InDeltaTime, double InFreqCutoffHz);
	static double ClampDeltaTime(double InDeltaTime);
	static double ClampFreqToFramerate(double InHz, double InDeltaTime);

	double PrevValue = 0.0;
	double PrevRawValue = 0.0;
	double PrevValueDerivative = 0.0;
	bool bIsFirstRun = true;
};

/** How an auxiliary volume computes its correction. */
UENUM(BlueprintType)
enum class EAuxVolumeMatchingMode : uint8
{
	/** Replicate the source bone's distance-to-floor on the target. Produces natural-looking
	 *  corrections that follow the source animation's floor relationship. */
	MatchSource		UMETA(DisplayName = "Match Source"),
	/** Push the pelvis up only when the target volume penetrates the floor.
	 *  Ignores the source — purely prevents the target from going underground. */
	Deintersect		UMETA(DisplayName = "Deintersect"),
};

/** Which point on the volume to use as the match anchor. */
UENUM(BlueprintType)
enum class EVolumeAnchor : uint8
{
	/** Match the lowest point of the volume (seat surface, floor contact) */
	Bottom		UMETA(DisplayName = "Bottom"),
	/** Match the highest point of the volume (harness hang point) */
	Top			UMETA(DisplayName = "Top"),
	/** Match the center of the volume (center of gravity) */
	Center		UMETA(DisplayName = "Center")
};

/** Which point along the depth axis to use for horizontal matching. */
UENUM(BlueprintType)
enum class EDepthAnchor : uint8
{
	/** No depth correction */
	None	UMETA(DisplayName = "None"),
	/** Match the front edge of the volume (forward direction) */
	Front	UMETA(DisplayName = "Front"),
	/** Match the back edge of the volume (backward direction) */
	Back	UMETA(DisplayName = "Back"),
	/** Match the depth center of the volume */
	Center	UMETA(DisplayName = "Center"),
};

/** Coordinate space for ground plane position and rotation.
 *  Temporary local definition — will be replaced by the shared IKRig enum when it lands. */
UENUM(BlueprintType)
enum class EPelvisVolumeGroundSpace : uint8
{
	/** Ground values are relative to the skeletal mesh component (default). */
	ComponentSpace	UMETA(DisplayName = "Component Space"),
	/** Ground values are in world space; converted to component space at runtime. */
	WorldSpace		UMETA(DisplayName = "World Space"),
};

/** Shape type for pelvis/auxiliary bone volumes. */
UENUM(BlueprintType)
enum class EPelvisVolumeShapeType : uint8
{
	/** Oriented bounding box. Cheaper but may produce small pops when the volume rotates past axis-aligned angles. */
	Box			UMETA(DisplayName = "Box"),
	/** Ellipsoid with semi-axes matching HalfExtents. Perfectly smooth floor contact during rotation — recommended for most cases. */
	Ellipsoid	UMETA(DisplayName = "Ellipsoid"),
};

/**
 * Defines a volume around a bone for orientation-aware floor contact distance.
 * Half-extents serve as box edges or ellipsoid semi-axes depending on the pair-level ShapeType.
 */
USTRUCT(BlueprintType)
struct FPelvisVolumeShape
{
	GENERATED_BODY()

	/** Offset from bone origin in bone-local space (cm).
	 *  Shift the volume center relative to the bone pivot. Useful when the bone pivot
	 *  is not at the geometric center of the body part (e.g. pelvis pivot is often
	 *  posterior — offset forward to center the volume on the torso). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	FVector LocalCenterOffset = FVector::ZeroVector;

	/** Half-extents in bone-local space (cm). X=forward, Y=lateral, Z=vertical.
	 *  Defines the volume size as a box or ellipsoid depending on the Shape setting.
	 *  Default (15, 10, 10): roughly pelvis-sized. Head volumes are typically smaller
	 *  (~8, 8, 10). Spine volumes are flatter (~12, 15, 8). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0.1"))
	FVector HalfExtents = FVector(15.0, 10.0, 10.0);

	/** Optional rotation of the volume in bone-local space.
	 *  Use when the bone's local axes don't align with the body part's natural axes.
	 *  For most bones the default (zero rotation) is correct. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape")
	FRotator LocalRotationOffset = FRotator::ZeroRotator;

	/** Expand the volume uniformly in all directions (cm).
	 *  Adds a safety margin to floor distance checks. Useful when the volume slightly
	 *  under-estimates the body part, causing the floor clamp to trigger too late.
	 *  Default (0): no expansion. Typical padding: 1-3 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shape", meta = (ClampMin = "0"))
	double Padding = 0.0;
};

/**
 * An additional bone volume pair to track against the floor.
 * Uses the same source/target volume matching approach as the pelvis:
 * the source bone's floor relationship is replicated on the target at its own scale.
 * When placed after FKChainsOp, bones like head or spine_05 are already FK-posed.
 */
USTRUCT(BlueprintType)
struct FAuxiliaryBoneVolume : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

#if WITH_EDITOR
	UE_API virtual USkeleton* GetSkeleton(const FName InPropertyName) override;
#endif //WITH_EDITOR

	// ------------------------------------------------------------------
	// Bones
	// ------------------------------------------------------------------

	/** Display name for this auxiliary volume (e.g. "Head", "Spine 05"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bones", meta = (NotOverrideable))
	FName Label;

	/** Source skeleton bone whose floor relationship is read */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** Target skeleton bone to apply the floor correction to */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	// ------------------------------------------------------------------
	// Source Volume
	// ------------------------------------------------------------------

	/** Volume around the source bone used to measure distance to floor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Source Volume")
	FPelvisVolumeShape SourceVolume;

	// ------------------------------------------------------------------
	// Target Volume
	// ------------------------------------------------------------------

	/** Volume around the target bone used to measure distance to floor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target Volume")
	FPelvisVolumeShape TargetVolume;

	// ------------------------------------------------------------------
	// Volume Settings
	// ------------------------------------------------------------------

	/** Volume shape for this source/target pair.
	 *  Ellipsoid: smooth floor contact during rotation — recommended for most cases.
	 *  Box: cheaper but may produce small pops when the volume rotates past axis-aligned angles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Volume Settings")
	EPelvisVolumeShapeType ShapeType = EPelvisVolumeShapeType::Ellipsoid;

	/** How this bone pair computes its floor correction.
	 *  Match Source: replicate the source bone's floor distance on the target. Follows the
	 *  source animation naturally — use for most body parts (head, spine).
	 *  Deintersect: push up only when the target volume penetrates the floor. Ignores the
	 *  source — use as a safety net when the source animation's floor relationship is irrelevant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Volume Settings")
	EAuxVolumeMatchingMode MatchingMode = EAuxVolumeMatchingMode::MatchSource;

	// ------------------------------------------------------------------
	// Settings
	// ------------------------------------------------------------------

	/** Per-entry weight for the floor correction (0-1).
	 *  Controls how strongly this auxiliary volume's correction contributes to the final
	 *  pelvis adjustment. Default (1.0): full contribution. Lower values blend the
	 *  correction toward zero. Use to reduce the influence of less important body parts
	 *  (e.g. 0.5 for spine, 1.0 for head). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	double Weight = 1.0;

	/** Enable or disable this auxiliary volume entry.
	 *  When disabled, the entry is skipped during floor correction — no cost. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	bool bEnabled = true;
};

/**
 * Alternate bone pair for volume anchor matching, applied as a pelvis correction.
 * Source/target bone names must match an existing Auxiliary Bone Volumes entry —
 * the volume shapes and shape type are looked up from that entry at initialization.
 */
USTRUCT(BlueprintType)
struct FMatchOverride : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

#if WITH_EDITOR
	UE_API virtual USkeleton* GetSkeleton(const FName InPropertyName) override;
#endif //WITH_EDITOR

	// ------------------------------------------------------------------
	// Bones
	// ------------------------------------------------------------------

	/** Source skeleton bone to measure anchor height from */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** Target skeleton bone to measure anchor height on */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	// ------------------------------------------------------------------
	// Settings
	// ------------------------------------------------------------------

	/** Which point on the volume to match vertically.
	 *  Bottom: seat surface contact. Top: harness hang point. Center: center of gravity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EVolumeAnchor Anchor = EVolumeAnchor::Bottom;

	/** Optional front/back matching along the bone's forward axis.
	 *  Slides the pelvis horizontally to align the specified depth point.
	 *  The depth axis is the source override bone's DepthForwardAxis projected onto the floor plane. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	EDepthAnchor DepthAnchor = EDepthAnchor::None;

	/** Which local axis of the override bone points 'forward' for depth matching.
	 *  Example: if the pelvis bone's Y axis points forward, set this to Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (EditCondition = "DepthAnchor != EDepthAnchor::None"))
	TEnumAsByte<EAxis::Type> DepthForwardAxis = EAxis::Y;

	/** Strength of the depth correction (0-1). Independent of MatchOverrideAlpha.
	 *  Use to fine-tune front/back positioning per cosmetic without affecting vertical matching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1",
				EditCondition = "DepthAnchor != EDepthAnchor::None"))
	double DepthWeight = 1.0;

	/** Strength of the lateral (side-to-side) correction (0-1). Matches the source bone's
	 *  lateral position to the target's, perpendicular to both the floor normal and the
	 *  depth forward axis. Use for motorbike leans, tilting seats, or any mounted pose
	 *  where the character should track side-to-side motion. 0 = disabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	double LateralWeight = 0.0;

	/** When true, floor penetration prevention (hard clamps) is reduced proportionally
	 *  to MatchOverrideAlpha. Prevents the floor constraint from fighting the override
	 *  matching during tilts and turns (e.g. motorbike leaning into a curve).
	 *  Turn off if you need floor protection even when override matching is active. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	bool bSuppressFloorClamp = true;
};

/** Source foot bone for airborne ground-clearance detection. */
USTRUCT(BlueprintType)
struct FAirborneFootBone : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

#if WITH_EDITOR
	UE_API virtual USkeleton* GetSkeleton(const FName InPropertyName) override;
#endif //WITH_EDITOR

	/** Display name for this foot bone (e.g. "Left Foot", "Right Foot"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Foot", meta = (NotOverrideable))
	FName Label;

	/** Source skeleton foot bone (e.g. foot_l, foot_r) */
	UPROPERTY(EditAnywhere, Category = "Airborne Foot", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference Bone;
};

/**
 * Settings for the Pelvis Volume retarget op.
 *
 * Complements PelvisMotionOp + FK Chains by adding 3D volume-based floor matching.
 * Place this op after PelvisMotionOp and FK Chains in the stack — it reads the
 * already-retargeted pelvis and FK-posed bones, then applies a translation-only
 * floor correction based on oriented volume support heights.
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Pelvis Volume Settings"))
struct FIKRetargetPelvisVolumeOpSettings : public FIKRetargetOpSettingsBase
{
	GENERATED_BODY()

	UE_API virtual const UClass* GetControllerType() const override;

	UE_API virtual void CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom) override;

#if WITH_EDITOR
	UE_API virtual USkeleton* GetSkeleton(const FName InPropertyName) override;
	
	UE_API virtual void AssignSkeletonAssets(const USkeleton* InSourceSkeleton, const USkeleton* InTargetSkeleton) override;
#endif

	// ------------------------------------------------------------------
	// Correction
	// ------------------------------------------------------------------

	/** Overall strength of pelvis floor matching. 0 = no correction; 1 = full correction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (ClampMin = "0", ClampMax = "1", DisplayName = "Weight"))
	double FloorMatchingWeight = 1.0;

	/** How close to the floor the source must be for full-strength correction, as a fraction
	 *  of pelvis height. e.g. 0.05 = full correction when within 5% of pelvis height from floor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1", DisplayName = "Falloff Offset"))
	double HeightFalloffOffsetPercent = 0.05;

	/** How gradually floor matching fades out as the source rises, as a fraction of pelvis height.
	 *  e.g. 0.20 = correction ramps from full to zero over 20% of pelvis height above the offset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction",
		meta = (ClampMin = "0.01", ClampMax = "1", UIMin = "0", UIMax = "1", DisplayName = "Falloff Distance"))
	double HeightFalloffDistancePercent = 0.20;

	/** Keeps floor matching active during inverted poses (handstands, breakdance).
	 *  Normally, floor matching deactivates when the pelvis is far from the floor.
	 *  When inverted, the pelvis is high up even though body parts are near the floor.
	 *  This setting extends the activation range proportionally to how inverted the
	 *  pelvis is, so floor corrections still apply. 0 = fixed range (no inversion
	 *  awareness, floor matching will cut out when upside down); 1 = fully adaptive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	double AdaptiveFalloffAlpha = 1.0;

	/** Hard floor clamp: prevents the target pelvis and auxiliary volumes from going below the floor,
	 *  even if the correction filter or matching would allow it. Runs after all other corrections. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction")
	bool bPreventPenetration = true;

	/** Smooth the floor correction over time to reduce jitter from volume rotation noise.
	 *  Uses a One Euro adaptive filter — fast motion tracks instantly, slow motion is smoothed.
	 *  Recommended ON for production; turn OFF for debugging raw correction values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction")
	bool bUseCorrectionFilter = true;

	/** One Euro filter settings for temporal smoothing of floor corrections. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (EditCondition = "bUseCorrectionFilter"))
	FPelvisVolumeOneEuroSettings CorrectionFilterSettings;

	// ------------------------------------------------------------------
	// Pelvis Volume
	// ------------------------------------------------------------------

	/** Source skeleton pelvis bone */
	UPROPERTY(EditAnywhere, Category = "Pelvis Volume", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourcePelvisBone;

	/** Target skeleton pelvis bone */
	UPROPERTY(EditAnywhere, Category = "Pelvis Volume", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetPelvisBone;

	/** Volume shape for pelvis source/target pair. Ellipsoid is smoother during rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pelvis Volume", meta = (DisplayName = "Shape"))
	EPelvisVolumeShapeType PelvisShapeType = EPelvisVolumeShapeType::Ellipsoid;

	/** Oriented volume around the source pelvis, used to compute floor contact distance.
	 *  Should approximate the source character's torso cross-section at pelvis height.
	 *  The volume rotates with the bone, providing orientation-aware floor contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pelvis Volume", meta = (DisplayName = "Source Volume"))
	FPelvisVolumeShape SourcePelvisVolume;

	/** Oriented volume around the target pelvis, used to compute floor contact distance.
	 *  Should approximate the target character's torso cross-section at pelvis height.
	 *  Size differences between source and target volumes drive proportional correction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pelvis Volume", meta = (DisplayName = "Target Volume"))
	FPelvisVolumeShape TargetPelvisVolume;

	// ------------------------------------------------------------------
	// Auxiliary Volumes
	// ------------------------------------------------------------------

	/** Additional source/target bone pairs to track against the floor (e.g. head, spine_05).
	 * Uses the same volume matching approach as the pelvis: the source bone's floor relationship
	 * is replicated on the target at its own scale. Requires this op after FKChainsOp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auxiliary Volumes",
		meta = (ReinitializeOnEdit, DisplayName = "Bone Volumes", TitleProperty = "Label"))
	TArray<FAuxiliaryBoneVolume> AuxiliaryBoneVolumes;

	/** Overall strength of all auxiliary volume corrections (0-1).
	 *  Scales every auxiliary volume's contribution uniformly. Default (1.0): full strength.
	 *  Use to globally dial down auxiliary influence without editing individual entries.
	 *  Set to 0 to disable all auxiliary corrections while keeping entries configured. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auxiliary Volumes",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1", DisplayName = "Weight"))
	double AuxiliaryVolumeWeight = 1.0;

	/** How much to account for size differences between source and target characters.
	 *  At 0, corrections use absolute distances (cm) — a 5cm gap on source becomes 5cm on target.
	 *  At 1, corrections scale proportionally — a taller target gets proportionally more clearance.
	 *  Only affects auxiliary volumes in Match Source mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Auxiliary Volumes",
		meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	double HeightRatioScale = 1.0;

	// ------------------------------------------------------------------
	// Ground Plane
	// ------------------------------------------------------------------

	/** Coordinate space for GroundPosition and GroundRotation.
	 *  Component Space (default): values are relative to the skeletal mesh component.
	 *  World Space: values are in world space and converted to component space at runtime.
	 *  Use World Space when the ground plane is driven by external gameplay systems
	 *  (e.g. vehicle floor, terrain slope detection). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Plane")
	EPelvisVolumeGroundSpace GroundPlaneSpace = EPelvisVolumeGroundSpace::ComponentSpace;

	/** Position of the ground plane origin (cm). Default (0,0,0): floor at component origin.
	 *  Can be driven by a retarget variable for dynamic terrain following.
	 *  For vehicles: set to the vehicle floor position each frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Plane")
	FVector GroundPosition = FVector::ZeroVector;

	/** Rotation of the ground plane. Default (0,0,0): flat horizontal floor.
	 *  Pitch/Roll tilt the floor surface. The floor normal is derived from this rotation.
	 *  Can be driven by a retarget variable. For slopes: match the terrain surface angle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ground Plane")
	FRotator GroundRotation = FRotator::ZeroRotator;

	// ------------------------------------------------------------------
	// Match Override
	// ------------------------------------------------------------------

	/** Blend from normal pelvis matching (0) to override bone matching (1).
	 *  When > 0, bypasses falloff and blends toward absolute matching.
	 *  Without override bones: acts as a forced matching alpha for vehicle seats / mounted poses.
	 *  With override bones: additionally blends toward the alternate bone anchor correction.
	 *  Drive from gameplay for smooth transitions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match Override", meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1"))
	double MatchOverrideAlpha = 0.0;

	/** Optional alternate bone pair for volume anchor matching. When MatchOverrideAlpha > 0,
	 *  the anchor height delta is measured between these bones' volumes instead of
	 *  the pelvis volumes, and the correction is applied to the pelvis.
	 *  Volumes and shape type are looked up from the matching Auxiliary Bone Volumes entry.
	 *  Use cases: hang gliders (match spine_05 top to harness point), COG matching (match torso center). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match Override", meta = (ReinitializeOnEdit))
	FMatchOverride MatchOverride;

	// ------------------------------------------------------------------
	// Airborne Compensation
	// ------------------------------------------------------------------

	/** Enable airborne compensation. When active, reduces floor matching corrections
	 *  during jumps and seated poses, optionally replacing them with volume anchor matching.
	 *  Detection uses pelvis velocity and/or foot ground clearance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation")
	bool bEnableAirborneCompensation = false;

	/** Source support height velocity (cm/s) above which the character may be jumping.
	 *  0 = velocity detection disabled. Uses volume support height, so it's
	 *  orientation-aware and immune to breakdance/handstand false positives.
	 *  Works with foot clearance detection (either channel triggers airborne). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ClampMin = "0", UIMin = "0",
				EditCondition = "bEnableAirborneCompensation"))
	double AirborneVelocityThreshold = 0.0;

	/** Minimum support height (cm) above the floor before velocity detection can activate.
	 *  Filters out small near-ground oscillations during locomotion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ClampMin = "0", UIMin = "0",
				EditCondition = "bEnableAirborneCompensation && AirborneVelocityThreshold > 0"))
	double AirborneHeightThreshold = 10.0;

	/** How long (seconds) either detection channel's conditions must hold before
	 *  airborne activates. 0 = immediate. Shared by velocity and foot channels. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ClampMin = "0", UIMin = "0",
				EditCondition = "bEnableAirborneCompensation"))
	double AirborneMinSustainedTime = 0.0;

	/** Source foot bones for ground-clearance detection. When ALL specified feet are above
	 *  AirborneFootHeightThreshold, airborne activates (catches seated/chair poses).
	 *  Leave empty to disable foot detection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ReinitializeOnEdit, TitleProperty = "Label",
				EditCondition = "bEnableAirborneCompensation"))
	TArray<FAirborneFootBone> AirborneFootBones;

	/** How far above the floor (cm) ALL foot bones must be before foot detection triggers.
	 *  Set high enough to avoid false positives from running flight phase (~10cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ClampMin = "0", UIMin = "0",
				EditCondition = "bEnableAirborneCompensation"))
	double AirborneFootHeightThreshold = 10.0;

	/** How fast the airborne alpha ramps up/down (units per second).
	 *  Higher = snappier transitions, lower = smoother but laggier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Airborne Compensation",
		meta = (ClampMin = "0.1", UIMin = "0.1",
				EditCondition = "bEnableAirborneCompensation"))
	double AirborneBlendSpeed = 5.0;

	// ------------------------------------------------------------------
	// Debug
	// ------------------------------------------------------------------

	/** Size multiplier for debug markers (support points, anchor indicators).
	 *  Default (3.0): visible at typical viewport distances. Increase for large characters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug",
		meta = (DisplayName = "Marker Size", ClampMin = "0.1", UIMin = "0.1", UIMax = "20.0"))
	double DebugDrawSize = 3.0;

	/** Thickness multiplier for debug lines (volume wireframes, correction vectors).
	 *  Default (0.2): thin lines that don't obscure the mesh. Increase for screenshots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug",
		meta = (DisplayName = "Line Thickness", ClampMin = "0.1", UIMin = "0.1", UIMax = "5.0"))
	double DebugDrawThickness = 0.2;

	/** Size of the debug ground plane quad (cm).
	 *  Default (100): covers a small area around the character. Increase for wide shots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug",
		meta = (DisplayName = "Ground Plane Size", EditCondition = "bDebugDrawFloorPlane",
				ClampMin = "10.0", UIMin = "10.0", UIMax = "500.0"))
	double GroundPlaneSize = 100.0;

	/** Draw the source pelvis volume (green) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Pelvis Source"))
	bool bDebugDrawSourceVolume = false;

	/** Draw the target pelvis volume before floor correction (cyan) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Pelvis Target"))
	bool bDebugDrawTargetVolume = false;

	/** Draw the resolved target pelvis volume after floor correction (white) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Pelvis Resolved"))
	bool bDebugDrawResolvedVolume = false;

	/** Draw source auxiliary bone volumes (light green) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Aux Source"))
	bool bDebugDrawAuxSourceVolumes = false;

	/** Draw target auxiliary bone volumes before correction (orange=active, gray=inactive) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Aux Target"))
	bool bDebugDrawAuxTargetVolumes = false;

	/** Draw resolved target auxiliary bone volumes after correction (bright white = active, dim gray = inactive) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Aux Resolved"))
	bool bDebugDrawAuxResolvedVolumes = false;

	/** Draw the floor plane indicator */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Floor Plane"))
	bool bDebugDrawFloorPlane = false;

	/** Draw the correction vector applied to the pelvis */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Correction Vector"))
	bool bDebugDrawCorrection = false;

	/** Draw airborne compensation state: foot markers, threshold indicators, alpha state */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Debug", meta = (DisplayName = "Airborne"))
	bool bDebugDrawAirborne = false;

};

// -------------------------------------------------------------------
// Cached runtime state
// -------------------------------------------------------------------

struct FPelvisVolumeSource
{
	FName BoneName;
	int32 BoneIndex = INDEX_NONE;
	double InitialHeight = 0.0; // retarget pose pelvis Z, for falloff percentage computation
	double RestSupportHeightRatio = 1.0; // TargetRestSupportHeight / SourceRestSupportHeight
};

struct FPelvisVolumeTarget
{
	FName BoneName;
	int32 BoneIndex = INDEX_NONE;
	double InitialHeight = 0.0; // retarget pose pelvis Z, for height-ratio scaling
	FVector FloorCorrectionDelta = FVector::ZeroVector; // translation-only floor correction applied this frame
};

struct FAuxBoneVolumeState
{
	int32 SourceBoneIndex = INDEX_NONE;
	int32 TargetBoneIndex = INDEX_NONE;
	double RestHeightRatio = 1.0; // TargetRestSupportHeight / SourceRestSupportHeight, for proportional scaling
};

struct FMatchOverrideState
{
	int32 SourceBoneIndex = INDEX_NONE;
	int32 TargetBoneIndex = INDEX_NONE;
	// Independent volume lookups — source and target can come from different entries
	int32 SourceAuxVolumeIndex = INDEX_NONE; // aux index for source bone (INDEX_NONE if pelvis)
	bool bSourceUsePelvisVolume = false;
	int32 TargetAuxVolumeIndex = INDEX_NONE; // aux index for target bone (INDEX_NONE if pelvis)
	bool bTargetUsePelvisVolume = false;
};

struct FAirborneFootState
{
	int32 BoneIndex = INDEX_NONE;
};

#if WITH_EDITOR
struct FAuxBoneVolumeDebugEntry
{
	// Source aux bone OBB
	FVector SourceBoxCenter = FVector::ZeroVector;
	FVector SourceBoxAxisX = FVector::ForwardVector;
	FVector SourceBoxAxisY = FVector::RightVector;
	FVector SourceBoxAxisZ = FVector::UpVector;
	FVector SourceHalfExtents = FVector::ZeroVector;
	FVector SourceSupportPoint = FVector::ZeroVector;
	double SourceSupportHeight = 0.0;

	// Target aux bone OBB (pre-correction, at predicted post-pelvis-correction position)
	FVector TargetBoxCenter = FVector::ZeroVector;
	FVector TargetBoxAxisX = FVector::ForwardVector;
	FVector TargetBoxAxisY = FVector::RightVector;
	FVector TargetBoxAxisZ = FVector::UpVector;
	FVector TargetHalfExtents = FVector::ZeroVector;
	FVector TargetSupportPoint = FVector::ZeroVector;
	double TargetSupportHeight = 0.0;

	// Shape type (shared by source and target)
	EPelvisVolumeShapeType ShapeType = EPelvisVolumeShapeType::Ellipsoid;

	// Correction applied by this aux entry
	double CorrectionMagnitude = 0.0;
	double FalloffWeight = 0.0;
	bool bActive = false; // true if falloff > 0 and correction applied
};

struct FPelvisVolumeDebugData
{
	// Source volume
	FVector SourceBoxCenter = FVector::ZeroVector;
	FVector SourceBoxAxisX = FVector::ForwardVector;
	FVector SourceBoxAxisY = FVector::RightVector;
	FVector SourceBoxAxisZ = FVector::UpVector;
	FVector SourceHalfExtents = FVector::ZeroVector;
	FVector SourceSupportPoint = FVector::ZeroVector;

	// Target volume (before correction)
	FVector TargetBoxCenter = FVector::ZeroVector;
	FVector TargetBoxAxisX = FVector::ForwardVector;
	FVector TargetBoxAxisY = FVector::RightVector;
	FVector TargetBoxAxisZ = FVector::UpVector;
	FVector TargetHalfExtents = FVector::ZeroVector;
	FVector TargetSupportPoint = FVector::ZeroVector;

	// Shape type (shared by source and target pelvis)
	EPelvisVolumeShapeType ShapeType = EPelvisVolumeShapeType::Ellipsoid;

	// Correction
	FVector UncorrectedPelvisPos = FVector::ZeroVector;
	FVector PreAuxPelvisPos = FVector::ZeroVector; // after pelvis floor correction, before aux correction
	FVector CorrectedPelvisPos = FVector::ZeroVector;
	double FalloffWeight = 0.0;
	double SourceSupportHeight = 0.0;
	double TargetSupportHeight = 0.0;

	// Ground plane (for debug drawing of the floor plane indicator)
	FVector PlaneNormal = FVector::UpVector;
	FVector PlanePoint = FVector::ZeroVector;

	// Airborne
	double AirborneAlpha = 0.0;
	bool bAirborneEnabled = false;
	bool bVelocityMet = false;
	bool bFeetMet = false;

	struct FAirborneFootDebug
	{
		FVector Position = FVector::ZeroVector; // source bone position (component space)
		double Height = 0.0; // height above floor plane
		bool bAboveThreshold = false;
	};
	TArray<FAirborneFootDebug> AirborneFootDebug;

	double AirborneHeightThreshold = 0.0;
	double AirborneFootHeightThreshold = 0.0;

	// Auxiliary bone volumes
	TArray<FAuxBoneVolumeDebugEntry> AuxEntries;

	bool bValid = false;
};
#endif

// -------------------------------------------------------------------
// Op
// -------------------------------------------------------------------

/**
 * Pelvis Volume retarget op.
 *
 * Complements PelvisMotionOp + FK Chains with 3D volume-based floor matching.
 * Uses an oriented volume (box or ellipsoid) to compute floor contact distance,
 * enabling correct behavior for prone, supine, rolling, and inverted orientations.
 *
 * Execution order: runs AFTER PelvisMotionOp and FK Chains. Reads the already-
 * retargeted pelvis and FK-posed bones from OutTargetGlobalPose, then applies a
 * translation-only floor correction along the floor normal.
 *
 * Stack placement: PelvisMotionOp → FK Chains → [this op] → IK Chains → RunIKRig
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Pelvis Volume"))
struct FIKRetargetPelvisVolumeOp : public FIKRetargetOpBase
{
	GENERATED_BODY()

	UE_API virtual bool Initialize(
		const FIKRetargetProcessor& InProcessor,
		const FRetargetSkeleton& InSourceSkeleton,
		const FTargetSkeleton& InTargetSkeleton,
		const FIKRetargetOpBase* InParentOp,
		FIKRigLogger& InLog) override;

	UE_API virtual void Run(
		FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual FIKRetargetOpSettingsBase* GetSettings() override;
	UE_API virtual const UScriptStruct* GetSettingsType() const override;
	UE_API virtual const UScriptStruct* GetType() const override;

	UE_API virtual void OnPlaybackReset() override;

	UE_API virtual void CollectRetargetedBones(TSet<int32>& OutRetargetedBones) const override;

	UE_API virtual void OnAddedToStack(
		const UIKRetargeter* InRetargetAsset,
		const FIKRetargetOpBase* InParentOp) override;

	UE_API virtual void OnAssignIKRig(
		const ERetargetSourceOrTarget SourceOrTarget,
		const UIKRigDefinition* InIKRig,
		const FIKRetargetOpBase* InParentOp) override;

	UE_API virtual void AnimGraphPreUpdateMainThread(
		USkeletalMeshComponent& SourceMeshComponent,
		USkeletalMeshComponent& TargetMeshComponent) override;

#if WITH_EDITOR
	UE_API virtual FText GetWarningMessage() const override;

	UE_API virtual void DebugDraw(
		FPrimitiveDrawInterface* InPDI,
		const FTransform& InSourceTransform,
		const FTransform& InComponentTransform,
		const double InComponentScale,
		const FIKRetargetDebugDrawState& InEditorState) const override;

	virtual bool HasDebugDrawing() override { return true; }
#endif

	// ------------------------------------------------------------------
	// Public API
	// ------------------------------------------------------------------

	/** Returns the floor correction translation delta applied this frame */
	UE_API FVector GetFloorCorrectionDelta() const;
	UE_API FName GetPelvisBoneName(ERetargetSourceOrTarget SourceOrTarget) const;
	UE_API int32 GetPelvisBoneIndex(ERetargetSourceOrTarget SourceOrTarget) const;

	UPROPERTY()
	FIKRetargetPelvisVolumeOpSettings Settings;

private:

	void Reset();

	/**
	 * Compute the support height of a volume projected onto a floor normal.
	 * Returns the signed height of the lowest volume point along the normal.
	 * Also outputs the support point position for debug drawing.
	 */
	static double ComputeSupportHeight(
		const FTransform& InPelvisTransform,
		const FPelvisVolumeShape& InVolume,
		EPelvisVolumeShapeType InShapeType,
		const FVector& InFloorNormal,
		FVector& OutSupportPoint,
		double* OutHalfSpan = nullptr);

	/** Compute the falloff weight based on source support height, offset, and effective falloff distance */
	static double ComputeFalloffWeight(double InSourceSupportHeight, double InFalloffOffset, double InEffectiveFalloffDistance);

	/**
	 * Compute the height of a volume anchor point (bottom, top, or center) along the floor normal.
	 * Reuses ComputeSupportHeight internally — single evaluation for all anchor modes.
	 */
	static double ComputeAnchorHeight(
		const FTransform& InBoneTransform,
		const FPelvisVolumeShape& InVolume,
		EPelvisVolumeShapeType InShapeType,
		EVolumeAnchor InAnchor,
		const FVector& InFloorNormal);

	FPelvisVolumeSource Source;
	FPelvisVolumeTarget Target;
	TArray<FAuxBoneVolumeState> AuxBoneStates;
	FMatchOverrideState MatchOverrideState;

	// Airborne state
	double PrevSourceSupportHeight = 0.0;
	double SustainedAirborneTime = 0.0;
	double AirborneAlpha = 0.0;
	TArray<FAirborneFootState> AirborneFootStates;

	FPelvisVolumeOneEuroFilter CorrectionFilter;
	FPelvisVolumeOneEuroFilter DepthCorrectionFilter;

	/** Cached target component transform for world-to-component space conversion. */
	FTransform CachedTargetComponentTransform = FTransform::Identity;

#if WITH_EDITOR
	FPelvisVolumeDebugData DebugData;
	static UE_API FCriticalSection DebugDataMutex;
#endif
};

// -------------------------------------------------------------------
// Scripting controller
// -------------------------------------------------------------------

/** The blueprint/python API for editing a Pelvis Volume Op */
UCLASS(MinimalAPI, BlueprintType)
class UIKRetargetPelvisVolumeController : public UIKRetargetOpControllerBase
{
	GENERATED_BODY()

public:

	/** Get the current op settings */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API FIKRetargetPelvisVolumeOpSettings GetSettings();

	/** Set the op settings */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetSettings(FIKRetargetPelvisVolumeOpSettings InSettings);

	/** Set the source pelvis bone name */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetSourcePelvisBone(FName InSourcePelvisBone);

	/** Get the source pelvis bone name */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API FName GetSourcePelvisBone();

	/** Set the target pelvis bone name */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetTargetPelvisBone(FName InTargetPelvisBone);

	/** Get the target pelvis bone name */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API FName GetTargetPelvisBone();

	/** Set the match override alpha. 0 = normal pelvis matching; 1 = override bone anchor matching.
	 *  Use for hang gliders, COG matching, or any scenario where a different bone pair drives the correction. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API void SetMatchOverrideAlpha(double InAlpha);

	/** Get the current match override alpha. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	UE_API double GetMatchOverrideAlpha();

private:
	FIKRetargetPelvisVolumeOpSettings* GetPelvisVolumeOpSettings() const;
};

#undef LOCTEXT_NAMESPACE

#undef UE_API
