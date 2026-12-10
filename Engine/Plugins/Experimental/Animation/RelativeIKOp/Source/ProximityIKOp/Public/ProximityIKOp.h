// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Retargeter/IKRetargetOps.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "Animation/BoneReference.h"
#include "Kismet/KismetMathLibrary.h"
#include "SpatialRetargetVolumeShape.h"
#include "SpatialRetargetDistanceWeight.h"
// TODO: Make retarget utils filters public and remove this
#include "ProximityIKOneEuroFilter.h"

#include "ProximityIKOp.generated.h"

#define UE_API PROXIMITYIKOP_API

#define LOCTEXT_NAMESPACE "ProximityIKOp"

struct FResolvedBoneChain;
struct FIKRigGoalContainer;
struct FIKRigGoal;

// ---------------------------------------------------------------------------
// Weapon handling mode
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EWeaponMode : uint8
{
	/** No weapon. Weapon properties hidden. Pure proximity pairing. */
	None            UMETA(DisplayName = "None"),
	/** Single weapon, both effectors grip (rifle, bow, two-handed sword). */
	TwoHanded       UMETA(DisplayName = "Two-Handed"),
	// Deprecated — migrated to TwoHanded at Initialize(). Kept for serialization.
	SingleHanded    UMETA(Hidden),
	/** Two separate weapons, one per effector (dual pistols, sword + shield). */
	DualWield       UMETA(DisplayName = "Dual Wield"),
	/** Glider held two-handed (hang glider, umbrella). Attaches to weapon_r/hand_attach_r.
	    Like TwoHanded but no aim axis correction. No weapon volume. Adds GliderOffset and per-hand offsets. */
	Glider          UMETA(DisplayName = "Glider"),
};

// ---------------------------------------------------------------------------
// Pair vector mapping mode — DEPRECATED, replaced by EAimAxisDirection::None
// Kept for serialization backward compat. Do not use in new code.
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EPairVectorMode : uint8
{
	Local           UMETA(DisplayName = "Local (Bone-Relative)"),
	AimAxis         UMETA(DisplayName = "Aim Axis"),
};

// ---------------------------------------------------------------------------
// Aim axis direction (None = local bone-relative mode, ±X/±Y/±Z = aim axis)
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EAimAxisDirection : uint8
{
	/** Use local bone-relative vector mapping (default for emotes, contact). */
	None     UMETA(DisplayName = "Off (Local Vector)"),
	PlusX    UMETA(DisplayName = "+X"),
	MinusX   UMETA(DisplayName = "-X"),
	PlusY    UMETA(DisplayName = "+Y"),
	MinusY   UMETA(DisplayName = "-Y"),
	PlusZ    UMETA(DisplayName = "+Z"),
	MinusZ   UMETA(DisplayName = "-Z"),
};

// ---------------------------------------------------------------------------
// Activation falloff curve
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EActivationFalloff : uint8
{
	/** Constant ramp. */
	Linear          UMETA(DisplayName = "Linear"),
	/** Smooth onset, sharper cutoff (T*T). */
	Quadratic       UMETA(DisplayName = "Quadratic"),
	/** Smooth at both ends — Hermite smoothstep. */
	SmoothStep      UMETA(DisplayName = "SmoothStep"),
};

// ---------------------------------------------------------------------------
// Deprecated — replaced by auto-pivot from grip geometry. Kept for serialization.
// ---------------------------------------------------------------------------

UENUM()
enum class EWeaponScalePivot : uint8
{
	AttachBone,
	Midpoint,
	MainHand,
	OffHand,
};

// ---------------------------------------------------------------------------
// Correction algorithm selection
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EProximityCorrectionMode : uint8
{
	SourceRelativePosition  UMETA(Hidden),
	SurfaceDistanceMatch    UMETA(Hidden),
	DirectionAndDistance     UMETA(Hidden),
};

// ---------------------------------------------------------------------------
// Effector category — determines which corrections and features apply
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EEffectorCategory : uint8
{
	/** Hands, fingers — volume proximity correction, weapon pairs, landmarks. */
	Tactile     UMETA(DisplayName = "Tactile (Hands)"),
	/** Feet, ankles — volume proximity + floor constraint + ground contact planting. */
	Grounded    UMETA(DisplayName = "Grounded (Feet)"),
	/** Pelvis, hips — volume proximity + floor height normalization. Uses Set Transform solver. */
	Structural  UMETA(DisplayName = "Structural (Pelvis)"),
};

// ---------------------------------------------------------------------------
// Ground plane coordinate space
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EProximityGroundSpace : uint8
{
	/** Ground values relative to the skeletal mesh component (default, more efficient). */
	ComponentSpace  UMETA(DisplayName = "Component Space"),
	/** Ground values in world space, converted to component space at runtime. */
	WorldSpace      UMETA(DisplayName = "World Space"),
};

// ---------------------------------------------------------------------------
// Effector — an IK goal bone to correct (hand, foot)
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityEffector : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

	/** Display name for this effector (e.g. "Left Hand", "Right Foot"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bones", meta = (NotOverrideable))
	FName Label;

	/** What kind of effector this is — determines which features are available.
	    Tactile: hands/fingers. Volume proximity, weapon pairs, landmarks.
	    Grounded: feet/ankles. Volume proximity + floor constraint + ground contact planting.
	    Structural: pelvis/hips. Volume proximity + floor height normalization. Uses Set Transform solver in IK Rig. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	EEffectorCategory Category = EEffectorCategory::Tactile;

	/** The effector bone on the SOURCE skeleton (e.g. hand, foot). */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** The effector bone on the TARGET skeleton. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	/** Optional toe bone on the SOURCE skeleton for two-signal planting discrimination.
	    When set, planting uses both ankle speed AND toe speed: foot stays planted when
	    EITHER bone is slow and touching floor. Catches heel-lift and tapping motions.
	    When empty (default), planting uses ankle speed only (existing behavior).
	    Typically: ball_l / ball_r (ball of foot). Only used for Grounded effectors. */
	UPROPERTY(EditAnywhere, Category = "Bones",
		meta = (ReinitializeOnEdit, NotOverrideable,
		        EditCondition = "Category == EEffectorCategory::Grounded"))
	FBoneReference SourceToeBone;

	/** Volume shape on the SOURCE skeleton for this effector. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Source Volume")
	FRetargetVolumeShape SourceVolume;

	/** Volume shape on the TARGET skeleton for this effector. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target Volume")
	FRetargetVolumeShape TargetVolume;

	/** Shape type for this effector's volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Volume Settings")
	ERetargetVolumeShapeType ShapeType = ERetargetVolumeShapeType::Ellipsoid;

	/** Per-effector weight multiplier. Range 0 to 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	double Weight = 1.0;

	/** Enable/disable this effector. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	bool bEnabled = true;

	// ─── Floor (Grounded / Structural only) ──────────────────────

	/** Height falloff: full floor constraint within this distance from floor (cm).
	    Below this height, floor correction is at full weight. Above, it fades out.
	    Default 8cm matches FloorConstraintOp. Increase for more gradual onset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "30.0"))
	double FloorFalloffOffset = 8.0;

	/** Height falloff: floor constraint fades over this distance beyond offset (cm).
	    FloorFalloffOffset + FloorFalloffDistance = total active range from floor.
	    Default 20cm. Wider = more gradual transition. Narrower = sharper cutoff. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "60.0"))
	double FloorFalloffDistance = 20.0;

	/** Floor correction strength. 1.0 = full correction (feet), lower = more slack (hands).
	    Tune per effector: tight for Grounded (floor penetration visible), loose for Tactile (hands
	    near floor can have more give during breakdancing, crawling, etc). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	double FloorCorrectionStrength = 1.0;

	// ─── Planting (Grounded + Tactile) ───────────────────────────

	/** Enable ground contact detection and foot planting.
	    When source foot volume touches floor AND source bone is slow, lock the target IK goal.
	    Two-signal detection: ground proximity x bone velocity. No animation curves needed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planting",
		meta = (EditCondition = "Category != EEffectorCategory::Structural"))
	bool bEnablePlanting = true;

	/** Source bone speed below which foot is considered plantable (cm/s).
	    Absolute value — floor is a fixed-size surface (not body-proportional).
	    Default 15: matches SpeedPlantingOp. Lower = stricter (fewer false plants).
	    Higher = more aggressive locking (catches slow slides). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planting",
		meta = (EditCondition = "Category != EEffectorCategory::Structural && bEnablePlanting",
				ClampMin = "0.0", UIMin = "5.0", UIMax = "50.0"))
	double PlantSpeedThreshold = 15.0;

	/** DEPRECATED (.bak132.3): Touching decision now uses FloorFalloffOffset (synchronized with
	    FloorWeight gate). Kept for serialization — not consumed at runtime. */
	UPROPERTY(BlueprintReadWrite, Category = "Planting",
		meta = (Hidden))
	double GroundContactDistance = 5.0;

	/** Spring strength (Hz) for planting blend. Critically damped (no overshoot).
	    Higher = snappier lock/unlock. Lower = smoother but mushier transitions.
	    Default 3.0 matches SpeedPlantingOp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planting",
		meta = (EditCondition = "Category != EEffectorCategory::Structural && bEnablePlanting",
				ClampMin = "0.1", UIMin = "1.0", UIMax = "10.0"))
	double PlantSpringStrength = 6.0;

	// ─── Effector Pins (per-effector prop association) ────────────

	/** Labels of AttachPins that this effector interacts with (e.g. weapon grips, prop handles).
	    Must match an AttachPin's Label property. System infers weapon mode from pin topology:
	    - No pin labels on any effector = no weapon constraint (None)
	    - Same pin label on two effectors = TwoHanded (both hands on one prop)
	    - Different pin labels per effector = DualWield (each hand on its own prop)
	    When empty (default), the legacy WeaponMode enum on EffectorPairs drives behavior. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effector Pins",
		meta = (ReinitializeOnEdit))
	TArray<FName> EffectorPinLabels;
};

// ---------------------------------------------------------------------------
// Tracking volume — a body part used as proximity reference (spine, thigh, pelvis)
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityTrackingVolume : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

	/** Display name for this volume (e.g. "Upper Spine", "Left Thigh"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bones", meta = (NotOverrideable))
	FName Label;

	/** The bone on the SOURCE skeleton this volume is attached to. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** The bone on the TARGET skeleton this volume is attached to. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	/** Volume shape on the SOURCE skeleton. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Source Volume")
	FRetargetVolumeShape SourceVolume;

	/** Volume shape on the TARGET skeleton. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target Volume")
	FRetargetVolumeShape TargetVolume;

	/** Shape type to use for distance computation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Volume Settings")
	ERetargetVolumeShapeType ShapeType = ERetargetVolumeShapeType::Ellipsoid;

	/** Enable/disable this tracking volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Volume Settings")
	bool bEnabled = true;
};

// ---------------------------------------------------------------------------
// Landmark — named local offset on a bone for sub-bone precision targeting.
//
// Landmarks are lightweight proximity anchors placed at specific points on a bone
// (nose tip, chin, eye corners, fingertips, etc.). Unlike tracking volumes, which
// model an entire body region as a 3D shape, landmarks are single points with an
// influence radius. This makes them ~3-4x cheaper per pair and ideal for fine-grained
// facial/hand detail where a full volume would be overkill.
//
// Distance is measured from the effector's VOLUME SURFACE (e.g. fingertips), not the
// bone origin (wrist). This means a 10cm radius on a nose landmark activates when
// fingertips approach the nose, not when the wrist does.
//
// Each landmark generates one pair per enabled effector (cartesian product). Pairs
// accumulate into the same weighted position buffers as tracking volumes, so landmarks
// and volumes blend naturally.
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityLandmark : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

	/** Human-readable name for this landmark (e.g. "nose_tip", "left_eye", "chin").
	    Used for debug display and artist identification. Not used for bone matching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Landmark", meta = (NotOverrideable))
	FName LandmarkName;

	/** The bone this landmark is attached to on the SOURCE skeleton.
	    The landmark position = this bone's world transform * SourceLocalOffset. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** The bone this landmark is attached to on the TARGET skeleton.
	    Usually the same-named bone as SourceBone (e.g. "head" on both skeletons). */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	/** Offset from the source bone origin in bone-local space (cm).
	    Example: nose tip on a head bone might be (12, 0, 2) — 12cm forward, 2cm up. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Position")
	FVector SourceLocalOffset = FVector::ZeroVector;

	/** Offset from the target bone origin in bone-local space (cm).
	    If left at zero, auto-computed from SourceLocalOffset scaled by the rest-pose
	    bone-length ratio (source-to-target). This handles differently-proportioned characters
	    automatically — only set this explicitly when the target's feature placement differs
	    beyond simple scaling (e.g. stylized vs realistic head shapes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Position")
	FVector TargetLocalOffset = FVector::ZeroVector;

	/** Controls weight falloff sharpness (cm).
	    Normal landmarks: full strength at distance 0, fading to near-zero at Radius.
	    Smaller values = sharper pull, larger = softer. Does NOT gate activation.
	    Pair-refinement landmarks: controls activation distance between cross-side landmarks.
	    The larger Radius of each cross-pair is used (max of A and B).
	    Typical values: nose/chin 8-12cm, eye 5-8cm, fingertip 3-5cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "50.0"))
	double Radius = 10.0;

	/** Blend weight for this landmark's contribution (0 = no effect, 1 = full).
	    Normal: multiplied with distance weight, effector weight, and LandmarkWeightMultiplier.
	    Pair refinement: multiplied with the paired landmark's Weight and PairLandmarkWeightMultiplier.
	    Use values < 1.0 for subtle landmarks that shouldn't dominate (e.g. ear tips). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double Weight = 1.0;

	/** Enable/disable this individual landmark. Disabled landmarks skip all processing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	bool bEnabled = true;

	/** When enabled, this landmark participates in effector pair refinement instead of
	    normal volume accumulation. Place on bones that are children of effectors in a pair
	    (fingertips, palms) — the system auto-detects which pair and side.
	    All cross-side combinations are built at init (A-side x B-side cartesian product).
	    Per frame, source landmark-to-landmark distance drives weight — close pairs activate,
	    distant ones are skipped (e.g. left index near right index = high weight).
	    Radius controls the activation distance between cross-side landmarks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair Refinement", meta = (ReinitializeOnEdit))
	bool bPairRefinement = false;
};

// ---------------------------------------------------------------------------
// Pole chain — elbow/knee de-intersection via pole vector rotation
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityPoleChain : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

	/** Display name for this pole chain (e.g. "Left Elbow", "Right Knee"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bones", meta = (NotOverrideable))
	FName Label;

	/** Pole bone on SOURCE skeleton (elbow/knee). Used for source-aware intersection. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourcePoleBone;

	/** Pole bone on TARGET skeleton (elbow/knee). Sphere placed here for intersection check. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetPoleBone;

	/** Chain start bone on TARGET skeleton (shoulder/hip). The rotation pivot. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetChainStartBone;

	/** Chain end bone on TARGET skeleton (hand/foot). Defines chain axis with start bone. */
	UPROPERTY(EditAnywhere, Category = "Bones", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetChainEndBone;

	/** Radius (cm) of the collision sphere placed at the pole bone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "30.0"))
	double SphereRadius = 8.0;

	/** Local offset from pole bone before intersection test. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	FVector SphereOffset = FVector::ZeroVector;

	/** Strength of the pole vector correction (0 = off, 1 = full correction). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double Weight = 1.0;

	/** Reference radius (cm) for pole vector stability weighting.
	    Correction fades linearly as the pole bone approaches the chain axis.
	    At this radius the correction is full; at zero it's zero.
	    0 = auto-compute from rest pose (default). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "30.0"))
	double PoleStabilityRadius = 0.0;

	/** Enable this pole chain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings")
	bool bEnabled = true;

	/** Tracking volumes to exclude from pole vector de-intersection.
	    Each entry is a target bone name matching a TrackingVolume's TargetBone.
	    Use to exclude large volumes (e.g. pelvis) that destabilize nearby knee poles. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings",
		meta = (EditCondition = "bEnabled", EditConditionHides))
	TArray<FName> ExcludedVolumeBones;
};

// ---------------------------------------------------------------------------
// Root attach pin — volume-based proximity correction for root-attached bones
//
// Root-attached bones ("attach", "attach_emote_01") sit at (0,0,0) rest and
// get 1:1 translation deltas during retargeting, placing props at wrong offsets
// on differently-proportioned skeletons. Root attach pins are volumeless points
// that participate in the tracking volume proximity system — the same correction
// modes, distance weights, and weighted accumulation that position hands/feet
// now position props proportionally relative to the body.
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityAttachPin : public FIKRetargetOpSkeletonProvider
{
	GENERATED_BODY()

	/** Display name for this pin (e.g. "Glider", "Surfboard", "Backpack"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins", meta = (NotOverrideable))
	FName Label;

	/** Enable/disable this root attach pin entry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins")
	bool bEnabled = true;

	/** The bone to pin on the SOURCE skeleton (e.g. "attach"). */
	UPROPERTY(EditAnywhere, Category = "Root Attach Pins", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference SourceBone;

	/** The bone to pin on the TARGET skeleton. */
	UPROPERTY(EditAnywhere, Category = "Root Attach Pins", meta = (ReinitializeOnEdit, NotOverrideable))
	FBoneReference TargetBone;

	/** Blend between uncorrected target position (0) and volume-corrected position (1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double TranslationAlpha = 1.0;

	/** Maximum distance (cm) at which tracking volumes affect this pin.
	    0 = all volumes always contribute (default, recommended for root-attached bones).
	    Set a positive value to limit correction to nearby volumes only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "500.0"))
	double DistanceThreshold = 0.0;

	/** Blend between current target rotation (0) and source rotation (1).
	    Source rotation preserves animation (sway, recoil). NOT volume-derived. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double RotationAlpha = 1.0;

	/** Uniform scale applied to the bone (resizes attached mesh). 1.0 = no scale.
	    Propagates to children when bPropagateToChildren is true — sockets inherit correctly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ClampMin = "0.0", UIMin = "0.5", UIMax = "2.0"))
	double BoneScale = 1.0;

	/** Propagate the pinned transform to all child bones (sockets inherit correctly). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins")
	bool bPropagateToChildren = true;

	/** Use effector-relative positioning instead of tracking volume D&D.
	    When true, computes pin position from nearby effector relationships (hands/feet that
	    interact with the prop) instead of body volume matching. Use for scene props (DJ booth,
	    stage, choreographed elements). Keep false for body-relative props (glider, weapon). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ReinitializeOnEdit))
	bool bEffectorRelative = false;

	// ─── Pin Volume (optional) ──────────────────────────────────

	/** Enable a volume around this pin for surface-to-surface distance measurement.
	    When disabled (default), the pin is a volumeless point — simpler and cheaper.
	    Enable when the prop has significant 3D extent (surfboards, gliders, shields). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Volume")
	bool bEnableVolume = false;

	/** Shape of the pin volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Volume",
		meta = (EditCondition = "bEnableVolume", EditConditionHides))
	ERetargetVolumeShapeType VolumeShape = ERetargetVolumeShapeType::Capsule;

	/** Center offset of the prop bounds in bone local space. Set at runtime from ABP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Volume",
		meta = (EditCondition = "bEnableVolume", EditConditionHides))
	FVector BoundsOrigin = FVector::ZeroVector;

	/** Half-extents of the prop bounds in local space. Set at runtime from ABP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Volume",
		meta = (EditCondition = "bEnableVolume", EditConditionHides))
	FVector BoundsExtent = FVector::ZeroVector;

	/** Bounding sphere radius for early-out optimization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Volume",
		meta = (EditCondition = "bEnableVolume", EditConditionHides))
	double BoundsRadius = 0.0;

	// ─── Contact Enforcement ────────────────────────────────────

	/** How strongly this pin pulls nearby effectors toward their source UVW position
	    within the pin volume (0=off, 1=full lock). Requires bEnableVolume.
	    Curve-drivable for per-moment animator control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Contact",
		meta = (ClampMin = "0.0", ClampMax = "1.0",
		        EditCondition = "bEnableVolume", EditConditionHides))
	double ContactWeight = 0.0;

	/** Source distance (cm) at which contact enforcement activates.
	    Only effectors within this distance of the pin volume center (in source pose)
	    receive contact votes. Set to ~arm length for scene props. 0 = disabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Contact",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "200.0",
		        EditCondition = "bEnableVolume && ContactWeight > 0", EditConditionHides))
	double ContactThreshold = 0.0;

	// ─── Anti-Penetration ──────────────────────────────────────

	/** How strongly this pin pushes away from body volumes to avoid clipping (0=off, 1=full push).
	    Source-aware: if source also penetrates a body volume, allows target same depth.
	    Requires bEnableVolume. Curve-drivable for per-moment animator control. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Anti-Penetration",
		meta = (ClampMin = "0.0", ClampMax = "1.0",
		        EditCondition = "bEnableVolume", EditConditionHides))
	double PenetrationAvoidance = 0.0;

	// ─── Reachability ──────────────────────────────────────────

	/** How strongly this pin shifts the pelvis closer when effectors can't reach their
	    contact point (0=off, 1=full deficit compensation). Only active when ContactWeight > 0.
	    Curve-drivable. Use for props that require hands/feet (swing, marimba, platforms). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Reachability",
		meta = (ClampMin = "0.0", ClampMax = "1.0",
		        EditCondition = "bEnableVolume && ContactWeight > 0", EditConditionHides))
	double ReachabilityCompensation = 0.0;

	// ─── Floor ─────────────────────────────────────────────────

	/** Floor correction strength (0=off, 1=full). Props at rest on the floor get height-
	    corrected along the ground plane normal — same D&D principle as effectors.
	    Proportional above floor, absolute below. Requires op-level bEnableFloor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Floor",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double FloorCorrectionStrength = 0.0;

	/** Height below which floor correction is at full weight (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Floor",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "30.0",
		        EditCondition = "FloorCorrectionStrength > 0", EditConditionHides))
	double FloorFalloffOffset = 8.0;

	/** Distance over which floor correction fades beyond offset (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Floor",
		meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "60.0",
		        EditCondition = "FloorCorrectionStrength > 0", EditConditionHides))
	double FloorFalloffDistance = 20.0;

	// ─── Proportional Placement ────────────────────────────────

	/** Body-proportional pin positioning weight (0=off, 1=full).
	    Expresses pin position as a relationship to the pelvis in a body-centric frame
	    (forward/right/up), then reconstructs proportionally on the target skeleton.
	    Use for props whose authored position depends on body proportions
	    (stool, drum kit, scene furniture). Bypasses AnchorReduction so floor-anchored
	    props still get proportion-aware placement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins|Proportional",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double ProportionalPlacementWeight = 0.0;
};

// ---------------------------------------------------------------------------
// Pre-decomposed volume transform (cached per frame to avoid redundant decomposition)
// ---------------------------------------------------------------------------

struct FCachedVolumeTransform
{
	FVector Center = FVector::ZeroVector;
	FVector AxisX = FVector::ForwardVector;
	FVector AxisY = FVector::RightVector;
	FVector AxisZ = FVector::UpVector;
	FVector Extents = FVector::ZeroVector;  // HalfExtents + Padding
	double MaxExtent = 0.0;                 // max component of Extents (for bounding-sphere early-out)
	ERetargetVolumeShapeType ShapeType = ERetargetVolumeShapeType::Ellipsoid;
};

// ---------------------------------------------------------------------------
// Runtime state per effector-volume combination (not serialized)
// ---------------------------------------------------------------------------

struct FProximityPairState
{
	int32 EffectorIdx = INDEX_NONE;  // index into Effectors array
	int32 VolumeIdx = INDEX_NONE;    // index into TrackingVolumes array

	int32 SrcEffectorBoneIdx = INDEX_NONE;
	int32 SrcVolumeBoneIdx = INDEX_NONE;
	int32 TgtEffectorBoneIdx = INDEX_NONE;
	int32 TgtVolumeBoneIdx = INDEX_NONE;

	/** Per-component scale: TargetRestRelPos / SourceRestRelPos, computed from retarget poses. */
	FVector RestProportionScale = FVector::OneVector;

	/** Average of abs(RestProportionScale) — cached to avoid recomputing per frame. */
	double AvgProportionScale = 1.0;

	/** Rest-pose surface-to-surface distance ratio (Target/Source) per volume-effector pair. */
	double RestDistanceRatio = 1.0;

	/** Per-pair calibration offset: zeros D&D correction at rest pose (fixes direction + residual distance error). */
	FVector RestCorrection = FVector::ZeroVector;

	/** Center-to-center rest distance ratio for Grounded effectors (shape-independent).
	    Surface-to-surface ratios depend on volume shape, producing amplification when
	    source/target volume aspect ratios differ. Center ratios are purely skeletal. */
	double RestCenterDistRatio = 1.0;

	/** Center-to-center rest correction for Grounded effectors. Maps from the center-based
	    ideal position to the actual target bone position at rest. Rotated at runtime by the
	    direction-change quaternion so it adapts when the effector-volume relationship changes. */
	FVector RestCenterCorrection = FVector::ZeroVector;

	/** Rest-pose target world direction for this pair (Grounded). Used to compute the
	    direction-change quaternion at runtime so CenterCorrection rotates with the
	    effector-to-volume spatial relationship instead of staying static. */
	FVector RestCenterTgtWorldDir = FVector::ZeroVector;

	/** Cached IK chain length for feasibility clamping. */
	double IKChainLength = 0.0;

	/** Index of the IK chain root bone for the effector (target skeleton), or INDEX_NONE. */
	int32 IKChainRootIdx = INDEX_NONE;

	/** True when this pair is a Grounded effector vs another Grounded effector's chain.
	    Skip at runtime when the effector is planted — overlap from big target feet
	    against the other foot's leg volumes is a proportion artifact, not a real collision. */
	bool bPeerGrounded = false;
};

// ---------------------------------------------------------------------------
// Runtime state per effector-landmark combination (not serialized)
// ---------------------------------------------------------------------------

struct FLandmarkPairState
{
	int32 EffectorIdx = INDEX_NONE;   // index into Effectors array
	int32 LandmarkIdx = INDEX_NONE;   // index into Landmarks array

	int32 SrcEffBoneIdx = INDEX_NONE;
	int32 TgtEffBoneIdx = INDEX_NONE;
	int32 SrcLmkBoneIdx = INDEX_NONE;
	int32 TgtLmkBoneIdx = INDEX_NONE;

	/** Per-component scale: TargetRestRelPos / SourceRestRelPos, computed from retarget poses. */
	FVector RestProportionScale = FVector::OneVector;

	/** Average of abs(RestProportionScale) — cached to avoid recomputing per frame. */
	double AvgProportionScale = 1.0;
};

// ---------------------------------------------------------------------------
// Effector pair constraint — preserves relative positioning between effectors
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct FProximityEffectorPair
{
	GENERATED_BODY()

	// ─── Pair ────────────────────────────────────────────────────

	/** Display name for this pair (e.g. "Rifle", "Pistol", "Heart Emote"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair", meta = (NotOverrideable))
	FName Label;

	/** Index of the first effector (e.g. main hand) in the Effectors array. */
	UPROPERTY(EditAnywhere, Category = "Pair", meta = (ReinitializeOnEdit, NotOverrideable))
	int32 EffectorA = 0;

	/** Index of the second effector (e.g. off hand) in the Effectors array. */
	UPROPERTY(EditAnywhere, Category = "Pair", meta = (ReinitializeOnEdit, NotOverrideable))
	int32 EffectorB = 1;

	/** Enable this pair constraint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair")
	bool bEnabled = true;

	// ─── Pair Activation ─────────────────────────────────────────

	/** Pair strength when active. 0 = off. 1 = full pair constraint.
	    Controls how strongly paired hands maintain their source relationship.
	    Rifle: 1.0 (rigid grip). Emote: 0.5-0.8 (soft contact). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double PairWeight = 0.5;

	/** Maximum source distance (cm) for pair activation.
	    Hands closer than this on source = pair engaged, farther = pair off.
	    Rifle grip: ~30. Katana: ~45. Emote hand contact: ~20.
	    Measured as off-hand-to-weapon distance for weapon modes,
	    hand-to-hand distance for emotes/contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (UIMin = "0.0", UIMax = "200.0",
				EditCondition = "WeaponMode != EWeaponMode::Glider", EditConditionHides))
	double PairRange = 30.0;

	// Deprecated name — kept for serialization backward compat.
	UPROPERTY()
	double PairActivationDistance = 0.0;

	/** Which effector anchors and which follows.
	    0 = A anchors, B follows. 0.5 = symmetric (default). 1 = B anchors, A follows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (ClampMin = "0.0", ClampMax = "1.0",
				EditCondition = "WeaponMode != EWeaponMode::Glider", EditConditionHides))
	double AnchorBias = 0.5;

	/** Enable effector-to-effector de-intersection for this pair's hands.
	    When ON (default), paired hands push apart if they overlap more than source.
	    Turn OFF to let the pair constraint fully govern hand-to-hand positioning
	    without de-intersection fighting it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (EditCondition = "WeaponMode != EWeaponMode::Glider", EditConditionHides))
	bool bEnablePairIntersection = true;

	/** Tracking volumes to exclude from pair gate and weapon de-intersection checks.
	    Each entry is a target bone name matching a TrackingVolume's TargetBone.
	    Excluded volumes still affect per-effector proximity correction and intersection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (EditCondition = "WeaponMode != EWeaponMode::Glider", EditConditionHides))
	TArray<FName> ExcludedVolumeBones;

	// ─── Deprecated pair properties (hidden, kept for serialization) ─
	// Collapsed into single activation ramp + auto-config from WeaponMode.

	UPROPERTY()
	double TargetMatch = 0.0;

	UPROPERTY()
	double TargetMatchDistance = 0.0;

	/** Activation ramp curve shape. SmoothStep gives smooth fade-in/out,
	    Linear gives proportional response, Quadratic gives fast-on slow-off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pair",
		meta = (EditCondition = "WeaponMode != EWeaponMode::Glider", EditConditionHides))
	EActivationFalloff ActivationFalloff = EActivationFalloff::SmoothStep;

	UPROPERTY()
	EPairVectorMode VectorMode = EPairVectorMode::Local;

	UPROPERTY()
	bool bAutoTargetMatchDistances = true;

	UPROPERTY()
	double AutoActivationMultiplier = 3.0;

	// ─── Weapon ──────────────────────────────────────────────────

	/** Weapon handling mode. Drives pin, scale, volume, aim, and auto activation distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon")
	EWeaponMode WeaponMode = EWeaponMode::None;

	// Deprecated — auto-detected from attach bone hierarchy. Kept for serialization.
	UPROPERTY()
	int32 WeaponEffector = 0;

	// Deprecated — replaced by auto-pivot from grip geometry. Kept for serialization + override path resolution.
	UPROPERTY()
	EWeaponScalePivot WeaponScalePivot = EWeaponScalePivot::AttachBone;

	// ─── Primary Weapon ──────────────────────────────────────────

	/** Bone name where the weapon is attached. Resolved every frame — change at runtime for weapon switching.
	    Supports socket names (auto-resolved to parent bone via USkeletalMesh::FindSocket). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None", EditConditionHides))
	FName AttachBoneName;

	/** Copy the source attach bone's animation (sway, recoil, procedural motion) to the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None", EditConditionHides))
	bool bPinAttachBone = false;

	/** Uniform scale applied to the attach bone (resizes weapon mesh) and to the hand-to-hand
	    vector in TwoHanded mode (preserves grip distance). 1.0 = no scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary",
		meta = (ClampMin = "0.0", UIMin = "0.5", UIMax = "2.0",
				EditCondition = "WeaponMode != EWeaponMode::None", EditConditionHides))
	double WeaponScale = 1.0;

	/** Enable fingertip landmark registration for weapon contact precision.
	    Uses pair refinement landmarks (bPairRefinement=true) on finger bones to
	    micro-nudge the weapon so finger contact matches source proportions.
	    TwoHanded and DualWield only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Registration",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && WeaponMode != EWeaponMode::Glider",
				EditConditionHides))
	bool bEnableFingerRegistration = false;

	/** Strength of finger registration nudge (0=off, 1=full correction).
	    Low values (0.2-0.4) give subtle refinement without fighting hand positioning.
	    High values prioritize finger contact over hand-to-weapon geometry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Registration",
		meta = (EditCondition = "bEnableFingerRegistration && WeaponMode != EWeaponMode::None && WeaponMode != EWeaponMode::Glider",
				EditConditionHides,
				ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	double FingerRegistrationWeight = 0.3;

	/** Off-hand contribution relative to main hand (0=main only, 1=equal).
	    Low for rifles (trigger hand dominates, ~0.3). High for bows (grip hand
	    is equally important, ~0.7-1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Registration",
		meta = (EditCondition = "bEnableFingerRegistration && WeaponMode != EWeaponMode::None && WeaponMode != EWeaponMode::Glider",
				EditConditionHides,
				ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	double OffHandRegistrationScale = 0.3;

	// ─── Primary Weapon Volume ───────────────────────────────────

	/** Enable de-intersection volume around the weapon. When the weapon clips through body tracking
	    volumes (crouching, aiming up/down), pushes paired effectors to clear the body.
	    Source-aware: preserves the same weapon-body overlap as the source animation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && WeaponMode != EWeaponMode::Glider", EditConditionHides))
	bool bEnableWeaponVolume = false;

	/** Shape of the weapon volume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && bEnableWeaponVolume", EditConditionHides))
	ERetargetVolumeShapeType WeaponVolumeShape = ERetargetVolumeShapeType::Ellipsoid;

	/** Center offset of the weapon bounds in attach bone local space. Set at runtime from ABP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && bEnableWeaponVolume", EditConditionHides))
	FVector WeaponBoundsOrigin = FVector::ZeroVector;

	/** Half-extents of the weapon bounds in attach bone local space. Set at runtime from ABP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && bEnableWeaponVolume", EditConditionHides))
	FVector WeaponBoundsExtent = FVector(25.0, 4.0, 4.0);

	/** Bounding sphere radius. Used for bounding-sphere early-out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (EditCondition = "WeaponMode != EWeaponMode::None && bEnableWeaponVolume", EditConditionHides))
	double WeaponBoundsRadius = 25.0;

	/** Extra clearance in cm added uniformly to all weapon volume axes during de-intersection.
	    0 = unchanged (default). 5 = +5cm clearance all around. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Primary Volume",
		meta = (UIMin = "0.0", UIMax = "15.0",
				EditCondition = "WeaponMode != EWeaponMode::None && WeaponMode != EWeaponMode::Glider && bEnableWeaponVolume", EditConditionHides))
	double WeaponVolumePadding = 0.0;

	// ─── Aim Axis (TwoHanded only) ──────────────────────────────

	/** Weapon aim axis direction. Off = local bone-relative vector mapping (emotes, contact).
	    +X/−X/etc = project source aim to world target point (firearms, bows). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Aim",
		meta = (EditCondition = "WeaponMode == EWeaponMode::TwoHanded", EditConditionHides))
	EAimAxisDirection AimAxisDirection = EAimAxisDirection::PlusX;

	/** Distance (cm) to project the source aim axis forward to create the aim target point.
	    Larger values approach parallel aim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Aim",
		meta = (ClampMin = "1.0", UIMin = "100.0", UIMax = "50000.0",
				EditCondition = "WeaponMode == EWeaponMode::TwoHanded && AimAxisDirection != EAimAxisDirection::None", EditConditionHides))
	double AimProjectionDistance = 10000.0;

	// ─── Secondary Weapon — Effector B (DualWield only) ──────────

	/** Bone name where the secondary weapon is attached (Effector B's side). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield", EditConditionHides))
	FName AttachBoneNameB;

	/** Copy the source secondary attach bone's animation to the target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield", EditConditionHides))
	bool bPinAttachBoneB = false;

	/** Uniform scale for the secondary weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary",
		meta = (ClampMin = "0.0", UIMin = "0.5", UIMax = "2.0",
				EditCondition = "WeaponMode == EWeaponMode::DualWield", EditConditionHides))
	double WeaponScaleB = 1.0;

	/** Enable de-intersection volume around the secondary weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield", EditConditionHides))
	bool bEnableWeaponVolumeB = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield && bEnableWeaponVolumeB", EditConditionHides))
	ERetargetVolumeShapeType WeaponVolumeShapeB = ERetargetVolumeShapeType::Ellipsoid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield && bEnableWeaponVolumeB", EditConditionHides))
	FVector WeaponBoundsOriginB = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield && bEnableWeaponVolumeB", EditConditionHides))
	FVector WeaponBoundsExtentB = FVector(25.0, 4.0, 4.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (EditCondition = "WeaponMode == EWeaponMode::DualWield && bEnableWeaponVolumeB", EditConditionHides))
	double WeaponBoundsRadiusB = 25.0;

	/** Extra clearance in cm added uniformly to all secondary weapon volume axes (same as WeaponVolumePadding). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Secondary Volume",
		meta = (UIMin = "0.0", UIMax = "15.0",
				EditCondition = "WeaponMode == EWeaponMode::DualWield && bEnableWeaponVolumeB", EditConditionHides))
	double WeaponVolumePaddingB = 0.0;

	// ─── Glider (Glider mode only) ──────────────────────────────────

	/** Local-space offset applied to glider AND both hands together.
	    Shifts the grip assembly — IK solver naturally reaches the offset hand positions.
	    X = forward/back along weapon, Y = left/right, Z = up/down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Glider",
		meta = (EditCondition = "WeaponMode == EWeaponMode::Glider", EditConditionHides))
	FVector GliderOffset = FVector::ZeroVector;

	/** Local-space offset applied to the glider mesh only (hands stay in place).
	    Adjusts the glider bone position relative to the grip — use for mesh registration tweaks.
	    X = forward/back along weapon, Y = left/right, Z = up/down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon|Glider",
		meta = (EditCondition = "WeaponMode == EWeaponMode::Glider", EditConditionHides))
	FVector GliderMeshOffset = FVector::ZeroVector;

};

// ---------------------------------------------------------------------------
// Debug draw info (editor only)
// ---------------------------------------------------------------------------

#if WITH_EDITOR

/** Pre-decomposed component-space volume for debug drawing. */
struct FProximityDebugVolume
{
	FVector Center = FVector::ZeroVector;
	FVector AxisX = FVector::ForwardVector;
	FVector AxisY = FVector::RightVector;
	FVector AxisZ = FVector::UpVector;
	FVector HalfExtents = FVector::ZeroVector;
	ERetargetVolumeShapeType ShapeType = ERetargetVolumeShapeType::Ellipsoid;
	bool bValid = false;
};

struct FProximityDebugPairInfo
{
	FVector OriginalGoalPos = FVector::ZeroVector;   // target effector bone position (before correction)
	FVector CorrectedGoalPos = FVector::ZeroVector;  // where the goal ended up (after lerp)
	FVector TgtVolumeBonePos = FVector::ZeroVector;   // tracking volume bone position (for connection line)

	int32 EffectorIdx = INDEX_NONE;
	int32 VolumeIdx = INDEX_NONE;

	double DistanceWeight = 0.0;
	double SourceDistance = 0.0;
	bool bActive = false;
};

struct FProximityDebugPairConstraintInfo
{
	FVector TargetPosA = FVector::ZeroVector;    // target A position (final, post-push + filter)
	FVector TargetPosB = FVector::ZeroVector;    // target B position (final, post-push + filter)
	FVector SourcePosA = FVector::ZeroVector;    // source A bone position
	FVector SourcePosB = FVector::ZeroVector;    // source B bone position
	FVector DesiredPosA = FVector::ZeroVector;   // where A would go (from B as anchor)
	FVector DesiredPosB = FVector::ZeroVector;   // where B would go (from A as anchor)
	double PairAlpha = 0.0;       // combined activation x weight
	double FactorA = 0.5;         // how much A moves (0 = anchor, 1 = full follower)
	double FactorB = 0.5;         // how much B moves
	double SourceDistance = 0.0;   // current source A<->B distance
	EAimAxisDirection AimAxisDirection = EAimAxisDirection::None;
	double WeaponScale = 1.0;
	EWeaponMode WeaponMode = EWeaponMode::None;
	bool bPinned = false;
	FVector WeaponVolCenter = FVector::ZeroVector;
	FVector WeaponVolExtents = FVector::ZeroVector;
	FVector WeaponVolAxisX = FVector::ForwardVector;
	FVector WeaponVolAxisY = FVector::RightVector;
	FVector WeaponVolAxisZ = FVector::UpVector;
	ERetargetVolumeShapeType WeaponVolShape = ERetargetVolumeShapeType::Ellipsoid;
	FVector WeaponPushDelta = FVector::ZeroVector;
	bool bWeaponVolumeActive = false;
	bool bActive = false;          // within activation distance
	bool bEnabled = true;          // pair setting enabled
};

struct FProximityDebugPoleInfo
{
	FVector SphereCenter = FVector::ZeroVector;
	FVector PushDelta = FVector::ZeroVector;
	FVector ChainAxis = FVector::ZeroVector;
	FVector ChainOrigin = FVector::ZeroVector;
	FVector ChainEnd = FVector::ZeroVector;
	double SphereRadius = 0.0;
	double RotationAngle = 0.0;
	bool bIntersecting = false;
	bool bValid = false;
};

struct FProximityDebugLandmarkInfo
{
	FVector SourceWorldPos = FVector::ZeroVector;
	FVector TargetWorldPos = FVector::ZeroVector;
	double Radius = 0.0;
	FName Name;
	bool bActive = false;   // contributing to at least one effector this frame
	bool bValid = false;
	bool bPairRefinement = false;  // true = pair-refinement mode (different visual)
};

struct FProximityDebugFloorEffectorInfo
{
	int32 EffectorIdx = INDEX_NONE;
	EEffectorCategory Category = EEffectorCategory::Tactile;
	FVector FloorProjection = FVector::ZeroVector;
	FVector FloorIdealPos = FVector::ZeroVector;
	FVector CurrentBonePos = FVector::ZeroVector;
	double SrcFloorDist = 0.0;
	double FloorWeight = 0.0;
	// Planting (Grounded only)
	bool bPlantingEnabled = false;
	bool bIsPlanted = false;
	FVector PlantLocation = FVector::ZeroVector;
	double SrcSpeed = 0.0;
	double ToeSpeed = 0.0;
	bool bSrcTouching = false;
	bool bHasToeBone = false;
};

struct FProximityDebugDrawInfo
{
	/** Per-effector volumes (source + target + resolved), indexed parallel to Settings.Effectors. */
	TArray<FProximityDebugVolume> EffectorSourceVolumes;
	TArray<FProximityDebugVolume> EffectorTargetVolumes;
	TArray<FProximityDebugVolume> EffectorResolvedVolumes;

	/** Per-tracking-volume volumes (source + target), indexed parallel to Settings.TrackingVolumes. */
	TArray<FProximityDebugVolume> TrackingSourceVolumes;
	TArray<FProximityDebugVolume> TrackingTargetVolumes;

	/** Per-pair correction info. */
	TArray<FProximityDebugPairInfo> Pairs;

	/** Per effector-pair constraint debug info. */
	TArray<FProximityDebugPairConstraintInfo> PairConstraints;

	/** Per pole chain debug info. */
	TArray<FProximityDebugPoleInfo> PoleChains;

	/** Per landmark debug info. */
	TArray<FProximityDebugLandmarkInfo> Landmarks;

	/** Floor + planting debug info for non-Tactile effectors. */
	FVector FloorPlanePoint = FVector::ZeroVector;
	FVector FloorPlaneNormal = FVector::UpVector;
	bool bFloorActive = false;
	TArray<FProximityDebugFloorEffectorInfo> FloorEffectors;

	bool bValid = false;
};
#endif

// ---------------------------------------------------------------------------
// Op settings
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType, meta = (DisplayName = "Proximity IK Settings"))
struct FIKRetargetProximityIKOpSettings : public FIKRetargetOpSettingsBase
{
	GENERATED_BODY()

	UE_API virtual const UClass* GetControllerType() const override;

	UE_API virtual void CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom) override;

	// ─── Correction ─────────────────────────────────────────────
	// Core behavior: algorithm, strength, range, smoothing, falloff tuning.

	// CorrectionMode deprecated — DirectionAndDistance is always used. Kept for serialization.
	UPROPERTY()
	EProximityCorrectionMode CorrectionMode = EProximityCorrectionMode::DirectionAndDistance;

	/** Master correction strength. 0 = no correction (raw retarget). 1 = full proximity matching.
	    Post-computation blend — does not affect which corrections are computed or their weights.
	    Full (1.0): production use. Partial (0.3-0.7): subtle correction, blending with other ops.
	    Zero (0.0): disable output without removing setup (useful for A/B comparison). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (ClampMin = "0.0", ClampMax = "1.0", UIMin = "0.0", UIMax = "1.0"))
	double Alpha = 1.0;

	/** Maximum activation range (cm) between effector and volume surface.
	    Pairs farther than this are skipped entirely (zero cost). Also caps landmark Radius.
	    Default (70): full-body coverage, all volumes contribute. Tight (30-40): only nearby
	    volumes affect hands — cheaper, more focused. Wide (100-150): very large characters.
	    Lower = cheaper (more pairs rejected early) but may miss distant volume influence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (ClampMin = "1.0", UIMin = "1.0", UIMax = "200.0"))
	double DistanceThreshold = 70.0;

	/** How far beyond IK chain length (as a multiplier) the correction is still trusted.
	    Within chain length: full correction. Beyond, up to this slack: smooth falloff.
	    Beyond slack: correction ignored (arm/leg can't physically reach).
	    1.0 (default): allows goals up to 2x chain length — generous, avoids pops.
	    Lower (0.5): tighter clamp, more conservative. Higher (2.0-3.0): very permissive.
	    Scales automatically with character proportions — same value works for all targets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction",
		meta = (ClampMin = "1.0", UIMin = "1.0", UIMax = "5.0"))
	double FeasibilityReachSlack = 1.0;

	/** Enable One Euro temporal filtering on corrected goal positions.
	    Smooths pops when the dominant volume/landmark switches between frames.
	    Keep ON for production. Turn OFF to see raw correction output during tuning. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction")
	bool bEnableFiltering = true;

	/** One Euro filter tuning parameters.
	    Responsiveness: how quickly the filter tracks fast motion (higher = snappier, more noise).
	    CutoffFrequency: smoothing at rest (lower = smoother, more latency). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (EditCondition = "bEnableFiltering"))
	FProximityIKOneEuroSettings FilterSettings;

	/** Falloff curve shape for distance-based weight.
	    Quadratic (default): smooth ease-out, natural feel. Best for most cases.
	    Linear: straight ramp, even falloff. Exponential: sharp peak near contact,
	    fast dropoff — use for very localized corrections (face, fingertips). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction")
	ESpatialDistanceWeightMode DistanceWeightMode = ESpatialDistanceWeightMode::Quadratic;

	/** Controls where the half-weight point falls on the distance falloff curve.
	    Low (0.05-0.2): weight drops quickly near threshold — tight, responsive correction.
	    High (0.5-0.9): weight stays strong far from threshold — broader, softer influence.
	    Default (0.15): balanced. Increase if corrections flicker at range boundaries.
	    Decrease if distant volumes contribute too much noise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (ClampMin = "0.01", ClampMax = "0.99", UIMin = "0.01", UIMax = "0.99"))
	double DistHalfPointLambda = 0.15;

	/** Minimum total weight (sum of all volume/landmark contributions) to apply correction.
	    Below this threshold, the effector stays uncorrected. Prevents jitter from weak signals.
	    Default (0.05): filters near-zero noise. Higher (0.1-0.2): more aggressive filtering,
	    but may delay activation. Zero: no gate, all corrections applied (noisier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "0.5"))
	double MinAccumulatedWeight = 0.05;

	/** Minimum weight relative to the strongest contributor per effector.
	    Contributors weaker than strongest x MinRelativeWeight are discarded.
	    Reduces noise from distant volumes that barely contribute to the weighted average.
	    0.1 (default): must have 10% of dominant influence. 0.0: all contribute.
	    0.3: aggressive — only top contributors survive. Good for reducing jitter
	    when many overlapping volumes fight for influence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Correction",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	double MinRelativeWeight = 0.1;

	// ─── Data ────────────────────────────────────────────────────
	// Define what bones to correct, what body shapes to measure against, and precision points.

	/** IK goal bones to correct based on body proximity (typically hands and feet).
	    Each effector is checked against every tracking volume and landmark — weighted
	    contributions are accumulated into a single corrected goal per effector.
	    Add one entry per IK chain end-effector (e.g. hand_l, hand_r, foot_l, foot_r).
	    Requires matching IK goals in the target IK Rig definition. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effectors",
		meta = (ReinitializeOnEdit, TitleProperty = "Label"))
	TArray<FProximityEffector> Effectors;

	/** Body-part volumes that effectors measure against (spine, thigh, pelvis, head, etc).
	    Each volume defines a 3D shape on both source and target skeletons. The surface-to-surface
	    distance between an effector and each tracking volume drives the correction weight.
	    Place on body bones with significant mass difference across characters.
	    Common setup: spine (1-3), pelvis, thighs (2), head. 6-8 volumes covers most cases. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tracking Volumes",
		meta = (ReinitializeOnEdit, TitleProperty = "Label"))
	TArray<FProximityTrackingVolume> TrackingVolumes;

	/** Enable landmark-based proximity correction. When disabled, all landmarks are skipped
	    regardless of their individual bEnabled flags. Use this to quickly A/B test landmark
	    influence without removing the landmark definitions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Landmarks")
	bool bEnableLandmarks = true;

	/** Weight multiplier for volume-accumulation landmarks (bPairRefinement = false).
	    Landmarks share weighted accumulation with tracking volumes — multiplier > 1 lets
	    active landmarks dominate, pulling goals toward precise sub-bone positions.
	    At 1.0: equal weight-per-unit with volumes. At 5.0: landmark outweighs a volume 5:1.
	    Face (nose, chin): 3.0-5.0. Body (chest, hip): 1.0-2.0. Default: 3.0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Landmarks",
		meta = (EditCondition = "bEnableLandmarks", ClampMin = "0.1", UIMin = "0.5", UIMax = "10.0"))
	double LandmarkWeightMultiplier = 3.0;

	/** Weight multiplier for pair-refinement landmarks (bPairRefinement = true).
	    Controls how quickly cross-side landmark pairs reach full activation in the pair constraint.
	    Higher = corrections kick in at greater landmark-to-landmark source distances.
	    Clapping hands (fingertip landmarks): 3.0-5.0. Heart-shape emote: 2.0-3.0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Landmarks",
		meta = (EditCondition = "bEnableLandmarks", ClampMin = "0.1", UIMin = "0.5", UIMax = "10.0"))
	double PairLandmarkWeightMultiplier = 3.0;

	/** Sub-bone precision points for fine-grained proximity targeting.
	    Much cheaper than tracking volumes — single point with an influence radius.
	    Two types: Volume landmarks (default) pull effectors toward bone positions (face, body).
	    Pair-refinement landmarks (bPairRefinement=true) refine hand-to-hand pairing precision.
	    Place on: nose tip, chin, fingertips, palm centers. Typical Radius: 5-12cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Landmarks",
		meta = (ReinitializeOnEdit, EditCondition = "bEnableLandmarks", TitleProperty = "LandmarkName"))
	TArray<FProximityLandmark> Landmarks;

	// ─── Features ────────────────────────────────────────────────
	// Secondary systems: pairing, de-intersection, pole vectors, prop pins.

	/** Enable effector pair constraints (weapon grips, hand contact, emotes).
	    When disabled, all pair processing is skipped — saves the full pair loop cost.
	    Toggle for quick A/B comparison without removing pair definitions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effector Pairs")
	bool bEnableEffectorPairs = true;

	/** Temporally smooth pair activation via One Euro filter (uses shared FilterSettings).
	    Prevents single-frame pops from brief interposition signals (big head + bow,
	    thin legs + katana). Keep ON for production. Turn OFF to debug raw pair activation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effector Pairs")
	bool bFilterPairAlpha = true;

	/** Paired effectors whose spatial relationship is preserved during interaction.
	    Each pair defines a weapon mode (TwoHanded, DualWield, Glider, or None for emotes)
	    and activation range (PairRange). When hands are within range on source, the pair
	    constraint maintains their relative position on target.
	    One entry per weapon/contact scenario. Typically driven by override sets at runtime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effector Pairs",
		meta = (ReinitializeOnEdit, EditCondition = "bEnableEffectorPairs", TitleProperty = "{Label} ({WeaponMode})"))
	TArray<FProximityEffectorPair> EffectorPairs;

	/** Push corrected effector goals out of tracking volumes after proximity correction.
	    Prevents hands/feet from visually clipping through the body. Runs as a post-pass
	    after all volume accumulation. Source-aware: only pushes when target penetrates more
	    than source (tolerates intentional contact poses). Keep ON for production. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection")
	bool bEnableIntersectionCheck = true;

	/** Extra clearance (cm) added to volume surfaces during intersection push.
	    Positive = hands hover slightly outside body. Zero = hands can touch surface exactly.
	    0.0 (default): natural contact. 1.0-3.0: conservative, prevents near-surface flickering.
	    Negative: allows slight penetration (rarely useful). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection",
		meta = (EditCondition = "bEnableIntersectionCheck", UIMin = "0.0", UIMax = "10.0"))
	double IntersectionPadding = 0.0;

	/** Push paired effector volumes apart when they overlap more on target than source.
	    Prevents paired hands from clipping through each other on characters with different
	    proportions. Only active when the pair is engaged (PairAlpha > 0).
	    OFF by default — enable if hand-to-hand clipping is visible on extreme characters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Intersection",
		meta = (EditCondition = "bEnableIntersectionCheck"))
	bool bEnableEffectorIntersection = true;

	/** Push elbows/knees away from the body when IK results cause them to intersect
	    tracking volumes. Uses rigid rotation around the chain axis — very cheap (~0.004ms).
	    Enable when arms/legs clip through torso on stocky or large-bodied characters.
	    Requires PoleChains setup below. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pole Vector")
	bool bEnablePoleVector = false;

	/** Elbow/knee chain definitions for pole vector de-intersection.
	    Each entry specifies a collision sphere on the pole bone (elbow or knee) and the
	    IK chain it belongs to. When the sphere penetrates a tracking volume, the entire
	    chain rotates around its axis to push the pole bone out.
	    Typical setup: one entry per arm/leg (4 total). SphereRadius: 5-10cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pole Vector",
		meta = (ReinitializeOnEdit, EditCondition = "bEnablePoleVector", TitleProperty = "Label"))
	TArray<FProximityPoleChain> PoleChains;

	/** Enable root-attached bone correction (gliders, surfboards, backpacks, props).
	    Pins are volumeless points that use the same proximity system as effectors.
	    When disabled, all pin processing is skipped. Toggle for A/B testing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins")
	bool bEnableAttachPins = true;

	/** Root-attached bones that move proportionally relative to the body.
	    Same correction modes and weighted accumulation as effectors — the proximity system
	    positions props just like it positions hands. Each pin defines a bone, correction mode,
	    and optional volume shape for intersection checks.
	    One entry per attached prop bone (e.g. glider attach, surfboard, backpack). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Root Attach Pins",
		meta = (ReinitializeOnEdit, EditCondition = "bEnableAttachPins", TitleProperty = "Label"))
	TArray<FProximityAttachPin> AttachPins;

	// ─── Floor ──────────────────────────────────────────────────
	// Ground plane awareness for Grounded (feet) and Structural (pelvis) effectors.
	// The floor is treated as a volume: same D&D proportional correction, same
	// ComputeSupportPointCached for volume-aware surface distances, same source ground truth.

	/** Enable floor awareness for Grounded and Structural effectors.
	    The floor acts as an additional volume: effector-to-floor distance is preserved
	    proportionally between source and target, using the same D&D algorithm as body volumes.
	    Tactile effectors are unaffected. Requires at least one Grounded or Structural effector. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor")
	bool bEnableFloor = false;

	/** Ground plane origin (cm). Zero = component origin (typical for flat ground).
	    Can be driven by retarget variable override for dynamic terrain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (EditCondition = "bEnableFloor"))
	FVector GroundPosition = FVector::ZeroVector;

	/** Ground plane orientation. Up-vector of this rotation defines the floor normal.
	    Zero = flat floor (normal = +Z). Tilt Pitch/Roll for slopes.
	    Can be driven by retarget variable override for dynamic terrain. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (EditCondition = "bEnableFloor"))
	FRotator GroundRotation = FRotator::ZeroRotator;

	/** Coordinate space for GroundPosition and GroundRotation.
	    ComponentSpace (default): relative to skeletal mesh component. More efficient.
	    WorldSpace: absolute world coordinates, converted to component space at runtime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Floor",
		meta = (EditCondition = "bEnableFloor"))
	EProximityGroundSpace GroundPlaneSpace = EProximityGroundSpace::ComponentSpace;

	/** Draw tracking volume wireframes on both source and target skeletons.
	    Shows where the body proximity references are (spine, thigh, pelvis, etc).
	    Start here to verify volume placement and sizing. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawTrackingVolumes = false;

	/** Draw effector volume wireframes on both source and target skeletons.
	    Shows the hand/foot volumes used for proximity distance queries. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawEffectorVolumes = false;

	/** Draw resolved effector volumes (target volume at corrected goal position after all corrections).
	    Also shows source effector volumes for comparison. Useful for evaluating correction quality. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawResolvedVolumes = false;

	/** Draw correction arrows from original to corrected goal position, color-coded by weight.
	    Shows direction and magnitude of each proximity correction applied. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawCorrections = false;

	/** Draw dashed lines connecting each effector to the tracking volume bones it interacts with.
	    Shows which effector-volume pairs are active and their spatial relationships. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawConnections = false;

	/** Draw effector pair constraints: A-to-B connection lines (gray/magenta by activation),
	    desired position diamonds sized by follow factor, and asymmetry arrows.
	    Essential for tuning weapon grips and proximity pairing. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawEffectorPairs = false;

	/** Draw landmark points and their influence radius circles on both source and target skeletons.
	    Each landmark gets a unique color (golden-angle HSV spacing) — bright when actively
	    contributing to at least one effector, desaturated when inactive. Radius circles show the
	    influence sphere on each skeleton (target radii may differ from source when auto-scaled).
	    Note: text labels are not supported by the viewport debug renderer — use unique colors
	    and position relative to the bone to identify individual landmarks. */
	UPROPERTY(EditAnywhere, Category = "Debug",
		meta = (EditCondition = "bEnableLandmarks"))
	bool bDebugDrawLandmarks = false;

	/** Draw weapon de-intersection volumes as wireframes at the attach bone.
	    Yellow when idle, red-orange when actively pushing hands away from the body.
	    Use this to fit capsule/box shapes to your weapon geometry. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawWeaponVolumes = false;

	/** Draw pole vector de-intersection: collision spheres (green/red), chain axis lines,
	    push direction arrows, and rotation arc indicators. Shows elbow/knee push-out behavior. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDebugDrawPoleVector = false;

	/** Draw floor plane grid, per-effector floor projection lines, D&D ideal positions,
	    and foot planting lock indicators. Shows floor correction and ground contact state. */
	UPROPERTY(EditAnywhere, Category = "Debug",
		meta = (EditCondition = "bEnableFloor"))
	bool bDebugDrawFloor = false;

	/** Compute all corrections but do not apply them to the pose. Useful for visualizing what
	    the op would do without actually changing the animation. Combine with other debug toggles. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bDryRun = false;

	/** Log per-frame pipeline data (positions at each stage, weights, filter state) to
	    C:/Temp/ProximityIKLog.csv for oscillation diagnosis. Disable after capture. */
	UPROPERTY(EditAnywhere, Category = "Debug")
	bool bLogPipelineToFile = false;

	/** Set true from ABP to trigger full temporal state reset next frame.
	    Fire alongside bEnableAttachPins=true on emote start.
	    Consumed once per rising edge — stays armed while true, re-arms when ABP sets false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Proximity IK|Control")
	bool bRequestReset = false;

	/** Scale multiplier for debug draw markers (diamonds, cubes). Increase if markers are hard to see. */
	UPROPERTY(EditAnywhere, Category = "Debug", meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "20.0"))
	double DebugDrawSize = 3.0;

	/** Thickness multiplier for debug draw lines. Increase for high-DPI displays or when lines are hard to see. */
	UPROPERTY(EditAnywhere, Category = "Debug", meta = (ClampMin = "0.1", UIMin = "0.1", UIMax = "5.0"))
	double DebugDrawThickness = 0.2;

#if WITH_EDITOR
	UE_API virtual USkeleton* GetSkeleton(const FName InPropertyName) override;
#endif //WITH_EDITOR
};

// ---------------------------------------------------------------------------
// Op
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType, meta = (DisplayName = "Proximity IK"))
struct FIKRetargetProximityIKOp : public FIKRetargetOpBase
{
	GENERATED_BODY()

	UE_API virtual bool Initialize(
		const FIKRetargetProcessor& InProcessor,
		const FRetargetSkeleton& InSourceSkeleton,
		const FTargetSkeleton& InTargetSkeleton,
		const FIKRetargetOpBase* InParentOp,
		FIKRigLogger& Log) override;

	UE_API virtual void Run(
		FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual void RunAfterParent(
		FIKRetargetProcessor& InProcessor,
		const double InDeltaTime,
		const TArray<FTransform>& InSourceGlobalPose,
		TArray<FTransform>& OutTargetGlobalPose) override;

	UE_API virtual FIKRetargetOpSettingsBase* GetSettings() override;

	UE_API virtual const UScriptStruct* GetSettingsType() const override;

	UE_API virtual const UScriptStruct* GetType() const override;

	UE_API virtual const UScriptStruct* GetParentOpType() const override;

	UE_API virtual void OnPlaybackReset() override;

	UE_API virtual void AnimGraphPreUpdateMainThread(USkeletalMeshComponent& SourceMeshComponent, USkeletalMeshComponent& TargetMeshComponent) override;

	UE_API virtual void CollectRetargetedBones(TSet<int32>& OutRetargetedBones) const override;

	UPROPERTY()
	FIKRetargetProximityIKOpSettings Settings;

#if WITH_EDITOR
public:
	UE_API virtual void DebugDraw(
		FPrimitiveDrawInterface* InPDI,
		const FTransform& InSourceTransform,
		const FTransform& InComponentTransform,
		const double InComponentScale,
		const FIKRetargetDebugDrawState& InEditorState) const override;

	virtual bool HasDebugDrawing() override { return true; }
#endif

private:

	/** Resets all temporal smoothing state (filters, EMA caches, pair alpha, planting springs).
	 *  Called from manual reset, auto-discontinuity, and OnPlaybackReset.
	 *  Does NOT reset PrevEffectorFKPositions (discontinuity detection input) or bResetConsumed. */
	void ResetTemporalState();

	/** Flattened effector x volume runtime states. */
	TArray<FProximityPairState> PairStates;

	/** Resolved bone indices per effector (source, target). INDEX_NONE if invalid. */
	TArray<TPair<int32, int32>, TInlineAllocator<8>> EffectorBoneIndices;

	/** Resolved bone indices per tracking volume (source, target). INDEX_NONE if invalid. */
	TArray<TPair<int32, int32>, TInlineAllocator<16>> TrackingVolumeBoneIndices;

	/** Pointer to the parent RunIKRigOp (cached in Initialize). */
	const FIKRetargetRunIKRigOp* ParentRunIKRigOp = nullptr;

	/** Per-effector One Euro position filters. */
	TArray<ProximityIK::FOneEuroVectorFilter, TInlineAllocator<8>> EffectorFilters;

	/** Per-effector accumulation (cached to avoid per-frame allocation). */
	TArray<FVector, TInlineAllocator<8>> AccumWeightedPos;  // sum of W*IdealPos per effector
	TArray<double, TInlineAllocator<8>> AccumWeight;        // sum of W per effector
	TArray<FIKRigGoal*, TInlineAllocator<8>> EffectorGoals;

	/** Cached source distance per pair, indexed parallel to PairStates. Reused by intersection check. */
	TArray<double> SrcDistances;

	/** Cached final weight (distance * effector * global) per pair, indexed parallel to PairStates. */
	TArray<double> PairWeights;

	/** Max weight per effector (for relative weight filter). */
	TArray<double, TInlineAllocator<8>> MaxEffectorW;

	/** Per-effector IK chain info for feasibility clamping (avoids per-pair linear search). */
	struct FEffectorChainInfo
	{
		double ChainLength = 0.0;
		int32 ChainRootIdx = INDEX_NONE;
		double SrcChainLength = 0.0;    // source chain length for source-aware reachability
		int32 SrcChainRootIdx = INDEX_NONE; // source chain root bone index
		double AvgProportionScale = 1.0; // average target/source proportion across all pairs for this effector (scale-independent DistanceThreshold)
		FVector AvgRestProportionScale = FVector::OneVector; // per-axis average (for tangent-plane projection, .bak132.7)
		TArray<int32, TInlineAllocator<8>> ChainBoneIndices; // target bones in this effector's IK chain (for same-chain volume skip)
	};
	TArray<FEffectorChainInfo> EffectorChainInfos;

	/** Cached PairAlpha per effector pair (computed in pair constraint pass, used in intersection check). */
	TArray<double, TInlineAllocator<4>> PairAlphas;

	/** Previous frame's smoothed pair alpha (rate-clamp state). */
	TArray<double, TInlineAllocator<4>> SmoothedPairAlpha;

	/** Cached source grip clearance per pair — Max(SrcClearA, SrcClearB) on first active frame.
	    Used as self-calibrating ContactSlack so grip detection adapts to weapon OBB size. (.bak133.5) */
	TArray<double, TInlineAllocator<4>> CachedGripClearance;

	/** Cached aim correction rotation per pair (computed in Run(), applied to attach bone in RunAfterParent()). */
	TArray<FQuat, TInlineAllocator<4>> AimCorrectionQuats;

	/** Per-pair cached scaled hand→weapon offsets (Run() step 6b → RunAfterParent weapon positioning). */
	struct FWeaponScaleCache
	{
		FVector OffsetA = FVector::ZeroVector; // scaled target-frame: handA - weapon
		FVector OffsetB = FVector::ZeroVector; // scaled target-frame: handB - weapon
		bool bActive = false;
	};
	TArray<FWeaponScaleCache, TInlineAllocator<4>> CachedWeaponScale;

	/** Per-pair, per-side landmark indices for finger registration in RunAfterParent.
	    Built at init from pair refinement landmarks (bPairRefinement=true). */
	struct FPairSideLandmarks
	{
		TArray<int32, TInlineAllocator<4>> SideA; // landmark indices descending from EffectorA bone
		TArray<int32, TInlineAllocator<4>> SideB; // landmark indices descending from EffectorB bone
	};
	TArray<FPairSideLandmarks, TInlineAllocator<4>> PairLandmarkSides;

	/** Per-pair attach bone indices, resolved per frame but skipped when names unchanged. */
	struct FCachedPairBoneIndices
	{
		int32 SrcAttachIdx  = INDEX_NONE;
		int32 TgtAttachIdx  = INDEX_NONE;
		int32 SrcAttachIdxB = INDEX_NONE;   // DualWield secondary weapon
		int32 TgtAttachIdxB = INDEX_NONE;   // DualWield secondary weapon
		FTransform SrcSocketOffset  = FTransform::Identity;  // Socket-to-bone relative (primary)
		FTransform TgtSocketOffset  = FTransform::Identity;
		FTransform SrcSocketOffsetB = FTransform::Identity;  // DualWield secondary
		FTransform TgtSocketOffsetB = FTransform::Identity;
		int32 SrcParentIdx  = INDEX_NONE;
		int32 TgtParentIdx  = INDEX_NONE;
		int32 MainEffIdx    = -1;           // 0=A, 1=B — auto-detected from skeleton hierarchy
		int32 OffHandEffIdx = -1;           // opposite of MainEffIdx
		bool bSideAHoldsWeaponA = true;     // DualWield: EffectorA's chain holds weapon A (AttachBoneName)
		FName CachedNameA   = NAME_None;    // Last resolved AttachBoneName
		FName CachedNameB   = NAME_None;    // Last resolved AttachBoneNameB (DualWield)
		EWeaponMode CachedWeaponMode = EWeaponMode::None;  // Last resolved weapon mode
		FVector CachedGliderPinPos = FVector::ZeroVector;  // Glider: Run()-time pinned position
		FQuat   CachedGliderPinRot = FQuat::Identity;      // Glider: Run()-time pinned rotation
		TArray<bool, TInlineAllocator<16>> ExcludedVolumeMask; // [VolIdx] = true → skip in pair gate + weapon push
	};
	TArray<FCachedPairBoneIndices, TInlineAllocator<4>> CachedPairBones;

	/** Pre-decomposed volume transforms, computed once per frame at Run() start.
	    Layout: index 2*i = source, 2*i+1 = target. */
	TArray<FCachedVolumeTransform> CachedEffectorVolumes;   // 2 * NumEffectors
	TArray<FCachedVolumeTransform> CachedTrackingVolumes;   // 2 * NumVolumes

	/** Flattened effector x landmark runtime states (cartesian product). */
	TArray<FLandmarkPairState> LandmarkPairStates;

	/** Resolved bone indices per landmark (source, target). */
	TArray<TPair<int32, int32>> LandmarkBoneIndices;

	/** Auto-computed target offsets for landmarks with zero TargetLocalOffset. */
	TArray<FVector> AutoLandmarkTargetOffsets;

	/** Cross-side landmark pair for effector pair refinement (built in Initialize). */
	struct FLandmarkCrossPair
	{
		int32 PairIdx;      // index into Settings.EffectorPairs
		int32 LmkIdxA;     // landmark index on side A (effector A descendant)
		int32 LmkIdxB;     // landmark index on side B (effector B descendant)
		int32 SrcBoneA;    // resolved source bone for landmark A
		int32 TgtBoneA;    // resolved target bone for landmark A
		int32 SrcBoneB;    // resolved source bone for landmark B
		int32 TgtBoneB;    // resolved target bone for landmark B
	};
	TArray<FLandmarkCrossPair> LandmarkCrossPairs;

	/** Per effector-pair offset/count into LandmarkCrossPairs (indexed by pair index). */
	struct FCrossPairRange { int32 Offset = 0; int32 Count = 0; };
	TArray<FCrossPairRange> CrossPairRanges;

	/** Runtime state per pole chain (resolved bone indices + children to update). */
	struct FPoleChainState
	{
		int32 SrcPoleBoneIdx = INDEX_NONE;
		int32 TgtPoleBoneIdx = INDEX_NONE;
		int32 TgtChainStartIdx = INDEX_NONE;
		int32 TgtChainEndIdx = INDEX_NONE;
		FVector RestPoleDir = FVector::ZeroVector;  // retarget-pose pole direction (normalized, perp to chain axis)
		double RestPoleVecLen = 0.0;                // rest-pose perpendicular distance of pole bone from chain axis
		double CachedPoleAngle = 0.0;               // previous frame's applied angle (for rate-clamped smoothing)
		TArray<int32, TInlineAllocator<8>> AllChildrenWithinChain;
		TArray<int32, TInlineAllocator<16>> ChainSubtreeBoneIndices; // chain start + all descendants (for same-chain volume skip)
		TArray<bool, TInlineAllocator<16>> ExcludedVolumeMask; // [VolIdx] = true → skip in de-intersection
	};
	TArray<FPoleChainState> PoleChainStates;

	/** Runtime state per attach pin x tracking volume pair (cartesian product). */
	struct FAttachPinVolumePair
	{
		int32 PinIdx = INDEX_NONE;
		int32 VolumeIdx = INDEX_NONE;
		int32 SrcPinBoneIdx = INDEX_NONE;
		int32 SrcVolBoneIdx = INDEX_NONE;
		int32 TgtPinBoneIdx = INDEX_NONE;
		int32 TgtVolBoneIdx = INDEX_NONE;
		FVector RestProportionScale = FVector::OneVector;  // TgtRelPos / SrcRelPos (retarget pose)
		double AvgProportionScale = 1.0;                   // avg of abs(RestProportionScale)
		double RestDistanceRatio = 1.0;                    // TgtDist / SrcDist (bone-to-surface in retarget pose)
		FVector RestCorrection = FVector::ZeroVector;      // TgtRestPos - D&D(restPose): cancels rest-pose drift
		FVector CachedSrcDir = FVector::ZeroVector;        // direction from body to pin (Pass 1 → Pass 2)
	};
	TArray<FAttachPinVolumePair> AttachPinVolumePairs;

	/** Runtime state per attach pin x effector pair (for bEffectorRelative pins).
	    Positions pin relative to nearby effectors (hands/feet) instead of body volumes. */
	struct FAttachPinEffectorPair
	{
		int32 PinIdx = INDEX_NONE;
		int32 EffectorIdx = INDEX_NONE;
		int32 SrcEffBoneIdx = INDEX_NONE;   // resolved source effector bone
		int32 TgtEffBoneIdx = INDEX_NONE;   // resolved target effector bone
		double RestDistRatio = 1.0;         // TgtDist / SrcDist in retarget pose, clamped [0.2, 5.0]
		FVector RestCorrection = FVector::ZeroVector;  // zero-at-rest calibration
		double AvgProportionScale = 1.0;    // for threshold scaling
		FVector CachedSrcDir = FVector::ZeroVector;    // Pass 1 → Pass 2 direction cache
		double CachedSrcDist = 0.0;                    // Pass 1 → Pass 2 distance cache
	};
	TArray<FAttachPinEffectorPair> AttachPinEffectorPairs;

	/** Resolved bone indices per attach pin (source, target). */
	TArray<TPair<int32, int32>, TInlineAllocator<8>> AttachPinBoneIndices;

	/** Per-pin accumulation arrays (cached to avoid per-frame allocation). */
	TArray<FVector, TInlineAllocator<8>> PinAccumWeightedPos;  // sum of W*IdealPos per pin
	TArray<double, TInlineAllocator<8>> PinAccumWeight;        // sum of W per pin
	TArray<double, TInlineAllocator<8>> PinMaxW;              // max weight per pin (for relative weight filter)

	/** Per pin x volume pair cached data (indexed parallel to AttachPinVolumePairs). */
	TArray<double> PinPairWeights;   // cached weight per pair
	TArray<double> PinSrcDistances;  // cached source distance per pair

	/** Per-pin cached volume transforms (only valid for pins with bEnableVolume=true). */
	TArray<FCachedVolumeTransform> PinSrcCachedVolumes;  // source-side pin volume
	TArray<FCachedVolumeTransform> PinTgtCachedVolumes;  // target-side pin volume
	TArray<bool, TInlineAllocator<8>> PinHasVolume;      // quick per-pin bEnableVolume lookup

	/** Per-pin cached UVW proportion ratios (X=forward, Y=right, Z=up).
	    Computed at Initialize from retarget-pose body frame decomposition.
	    Used by ProportionalPlacementWeight to scale pin position proportionally. */
	TArray<FVector, TInlineAllocator<8>> PinProportionRatios;

	/** Index of the first enabled Structural effector — defines body frame origin (pelvis).
	    INDEX_NONE if no structural effector exists (UVW placement silently disabled). */
	int32 BodyFrameEffIdx = INDEX_NONE;

	/** Per-pin One Euro filters (temporal smoothing). */
	TArray<ProximityIK::FOneEuroVectorFilter, TInlineAllocator<8>> PinFilters;

	/** Previous frame source pin positions — ZeroVector means pin was inactive.
	    Used to detect activation transitions and teleports for settling guard. */
	TArray<FVector, TInlineAllocator<8>> PrevPinSrcPositions;

	/** Pin bone transforms saved at end of pin section in Run(), before effector
	    corrections and IK solve can displace them via hierarchy propagation.
	    Restored in RunAfterParent() to undo SetGlobalTransformAndUpdateChildren cascading. */
	TArray<FTransform, TInlineAllocator<8>> SavedPinTransforms;

	/** Frames remaining in cold-start blend. During warmup, filter output blends from raw
	    (deterministic, no oscillation) toward filtered as the filter builds velocity history. */
	int32 FilterWarmupFrames = 5;

	/** Monotonic frame counter for diagnostic logging. */
	int32 DiagFrameCounter = 0;

	/** Persistent log buffer — avoids per-frame FString allocation. Reset() keeps reservation. */
	FString DiagLogBuffer;

	/** Previous frame's source pelvis FK position — for stale-input detection in diagnostic log. */
	FVector PrevSourcePelvisFK = FVector::ZeroVector;

	/** Previous frame source effector FK positions — used to detect pose discontinuity
	    (emote transition, animation reset) and auto-reset all temporal state. */
	TArray<FVector, TInlineAllocator<8>> PrevEffectorFKPositions;

	/** Prevents re-triggering bRequestReset while CopySettingsAtRuntime keeps copying true. */
	bool bResetConsumed = false;

	/** Per-effector contact weight hold-off: instant activation, ~3-frame decay.
	    Prevents contact weight from toggling at the threshold boundary. */
	TArray<double, TInlineAllocator<8>> PrevContactWeight;

	/** Per-effector contact ideal position for continuity during hold-off decay.
	    When raw contact drops out but held weight is decaying, this provides
	    a stable position instead of snapping to zero. */
	TArray<FVector, TInlineAllocator<8>> PrevContactIdeal;

	/** Per-effector grip accumulator: peak-hold with decay.
	    Tracks temporal evidence of hand-to-weapon contact (ownership signal). */
	TArray<double, TInlineAllocator<8>> GripAccum;

	/** Per-effector previous frame weapon CW (for grip velocity sensor). */
	TArray<double, TInlineAllocator<8>> PrevGripCW;

	/** Per-pin cached anti-penetration push vector (EMA).
	    Damps OBB face-flip oscillation when pin is deep inside body volume. */
	TArray<FVector, TInlineAllocator<8>> CachedAntiPenPush;

	/** Per-pin cached engagement value (temporal hold).
	    Asymmetric: rises instantly with hand contact, decays slowly to hold
	    engagement during brief hand departures (drum strikes, transitions). */
	TArray<double, TInlineAllocator<8>> CachedPinEngagement;

	/** Per-pair cached clearance push vector (EMA).
	    Damps grip-point-vs-body-volume direction instability. */
	TArray<FVector, TInlineAllocator<8>> CachedClearancePush;

	/** Per-pair cached weapon volume push vector (EMA).
	    Damps weapon-vs-body-volume push instability from OBB orientation changes. */
	TArray<FVector, TInlineAllocator<8>> CachedWeaponPush;

	/** Per-effector cached D&D correction vector (EMA).
	    Damps correction reversals when hand sweeps across pin center. */
	TArray<FVector, TInlineAllocator<8>> CachedDnDCorrection;

	/** Per-effector cached intersection push vector (EMA).
	    Damps tracking-volume de-intersection oscillation when hand is deep inside
	    multiple overlapping body volumes. */
	TArray<FVector, TInlineAllocator<8>> CachedIntersectionPush;

	/** Per-effector frame count since last intersection detection (hold before decay). */
	TArray<int32, TInlineAllocator<8>> IntersectionHoldFrames;

	/** Per-effector floor activation scale: ratio of source volume Z extent to reference foot (5cm).
	    Scales WHEN floor correction activates (thresholds), not the correction itself (stays absolute). */
	TArray<double, TInlineAllocator<8>> FloorProportionScale;

	/** Per-pin floor distance ratio (TgtFloorDist_rest / SrcFloorDist_rest). */
	TArray<double, TInlineAllocator<8>> PinFloorDistanceRatios;

	// ─── Floor runtime state ────────────────────────────────────

	/** Per-effector previous applied GroundedFloorZ for rate-limiting.
	    Binary FlrW can toggle 30+ cm corrections on/off when the source foot
	    oscillates near the offset boundary. Rate-limiting the correction change
	    smooths the transformation while keeping the gate binary. (.bak131) */
	TArray<double, TInlineAllocator<8>> PreviousGroundedFloorZ;

	/** Per-effector: was CachedFloorWeight > 0 last frame? Decoupled from rate-limited
	    PreviousGroundedFloorZ to prevent hysteresis feedback loop. (.bak132.1) */
	TArray<bool, TInlineAllocator<8>> PreviousFloorWeightActive;

	/** Per-effector: was CachedSrcTouching true last frame? Used by the rate limiter
	    to require 2 consecutive airborne frames before releasing toward zero. Single-frame
	    CachedSrcTouching flicker (common on small-footed chars) must NOT trigger release,
	    because 300cm/s release loses ~5cm/frame and the spring bypass exposes it. (.bak132.5) */
	TArray<bool, TInlineAllocator<8>> RateLimiterWasTouching;

	/** Per-effector: time (seconds) since CachedSrcTouching was last true. Used to
	    extend hysteresis for Grounded effectors during bounce returns — prevents the
	    dead zone where PreviousFloorWeightActive dies and re-engagement threshold drops
	    from PropOffset+HysteresisBand to PropOffset. 150ms covers dance bounce durations
	    without interfering with genuine liftoff (foot passes through the band in <15ms
	    at jump velocities). (.bak132.8) */
	TArray<double, TInlineAllocator<8>> GroundedAirborneTimer;

	/** Cached target component transform for world-to-component space conversion.
	    Populated via AnimGraphPreUpdateMainThread() on the game thread (PIE/runtime).
	    Stays Identity in editor preview (no AnimGraph) — transform is a no-op. */
	FTransform CachedTargetComponentTransform = FTransform::Identity;

	/** Per-frame cached ground plane (computed once at Run() start, component space). */
	FVector CachedPlanePoint = FVector::ZeroVector;
	FVector CachedPlaneNormal = FVector::UpVector;

	/** Per-effector floor correction data, computed in Initialize() from retarget pose.
	    Only allocated for effectors with Category != Tactile. */
	struct FEffectorFloorState
	{
		int32 EffectorIdx = INDEX_NONE;  // index into Settings.Effectors
		double FloorDistanceRatio = 1.0; // TgtFloorDist_rest / SrcFloorDist_rest
	};
	TArray<FEffectorFloorState> EffectorFloorStates;

	// ─── Planting runtime state ─────────────────────────────────

	/** Source foot contact classification — what part of the foot is touching the floor.
	    Determined from ankle/toe height differential and tangent speed. (.bak132.3) */
	enum class EFootContactType : uint8
	{
		Air,       // Not touching floor
		Flat,      // Full foot planted (ankle and toe near floor)
		Heel,      // Heel contact, toe elevated (dorsiflexed)
		Toe,       // Toe contact, heel elevated (plantarflexed / tiptoeing)
		Sliding    // On floor but moving tangentially (source observation)
	};

	/** Per-effector ground contact state for Grounded + Tactile effectors with bEnablePlanting. */
	struct FGroundContactState
	{
		int32 EffectorIdx = INDEX_NONE;
		int32 SrcToeBoneIdx = INDEX_NONE;                 // resolved toe bone, INDEX_NONE if not configured
		bool bIsPlanted = false;
		bool bFirstFrame = true;
		EFootContactType ContactType = EFootContactType::Air;
		EFootContactType PendingContactType = EFootContactType::Air; // contact-type-aware confirmation (.bak133.2 F2)
		int32 ConfirmFrameCount = 0;                              // consecutive frames of PendingContactType
		FVector PlantLocation = FVector::ZeroVector;
		FVector PreviousSrcSupportPos = FVector::ZeroVector; // bone center for velocity
		FVector PreviousToePos = FVector::ZeroVector;      // toe bone position for velocity
		FVectorSpringState SpringState;                   // critically damped spring for smooth transitions
		FVector CurrentPosition = FVector::ZeroVector;    // spring-blended position
		FVector SrcPosAtPlant = FVector::ZeroVector;      // source bone pos when plant engaged (.bak132.6)
		FVector PlantTangentBase = FVector::ZeroVector;   // initial tangent component of PlantLocation (.bak132.6)
	};
	TArray<FGroundContactState> GroundContactStates;

#if WITH_EDITOR
	static UE_API FCriticalSection DebugDataMutex;
	mutable FProximityDebugDrawInfo DebugDrawInfo;

	/** Draw an oriented volume wireframe — ellipsoid (3 rings) or box. */
	static void DrawOrientedVolume(
		FPrimitiveDrawInterface* InPDI,
		const FVector& InCenter,
		const FVector& InAxisX, const FVector& InAxisY, const FVector& InAxisZ,
		const FVector& InHalfExtents,
		ERetargetVolumeShapeType InShapeType,
		const FLinearColor& InColor,
		uint8 InDepthPriority,
		float InThickness);
#endif

	// -- Internal helpers (implemented in .cpp) --

	/** Compute the support point on an ellipsoid or box in a given direction. */
	static FVector ComputeSupportPoint(
		const FTransform& BoneTransform,
		const FRetargetVolumeShape& Volume,
		ERetargetVolumeShapeType ShapeType,
		const FVector& Direction);

	/** Compute signed distance between two volumes (positive = gap, negative = overlap). */
	static double ComputeVolumePairDistance(
		const FTransform& BoneTransformA,
		const FRetargetVolumeShape& VolumeA,
		ERetargetVolumeShapeType ShapeTypeA,
		const FTransform& BoneTransformB,
		const FRetargetVolumeShape& VolumeB,
		ERetargetVolumeShapeType ShapeTypeB);

	/** Compute surface points, direction, and signed distance between two volumes. */
	static void ComputeVolumeSurfacePoints(
		const FTransform& BoneTransformA,
		const FRetargetVolumeShape& VolumeA,
		ERetargetVolumeShapeType ShapeTypeA,
		const FTransform& BoneTransformB,
		const FRetargetVolumeShape& VolumeB,
		ERetargetVolumeShapeType ShapeTypeB,
		FVector& OutSurfaceA,
		FVector& OutSurfaceB,
		FVector& OutDirection,
		double& OutSignedDistance);

	/** Compute the support point using a pre-decomposed volume transform (skips quat/transform work). */
	static FVector ComputeSupportPointCached(
		const FCachedVolumeTransform& Vol,
		const FVector& Direction);

	/** Signed clearance from a world-space point to the nearest volume surface.
	 *  Returns positive if outside, negative if inside.
	 *  OutPushDir is the outward direction to push the point to increase clearance. */
	static double NearestSurfaceClearance(
		const FCachedVolumeTransform& Vol,
		const FVector& Point,
		FVector& OutPushDir);

	/** Compute signed distance between two pre-decomposed volumes. */
	static double ComputeVolumePairDistanceCached(
		const FCachedVolumeTransform& A,
		const FCachedVolumeTransform& B);

	/** Compute surface points, direction, and signed distance between two pre-decomposed volumes. */
	static void ComputeVolumeSurfacePointsCached(
		const FCachedVolumeTransform& A,
		const FCachedVolumeTransform& B,
		FVector& OutSurfaceA,
		FVector& OutSurfaceB,
		FVector& OutDirection,
		double& OutSignedDistance);

};

// ---------------------------------------------------------------------------
// Controller (Blueprint/Python API)
// ---------------------------------------------------------------------------

UCLASS(MinimalAPI, BlueprintType)
class UIKRetargetProximityIKController : public UIKRetargetOpControllerBase
{
	GENERATED_BODY()

public:

	/** Get the current op settings. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	FIKRetargetProximityIKOpSettings GetSettings();

	/** Set the op settings. */
	UFUNCTION(BlueprintCallable, Category = Settings)
	void SetSettings(FIKRetargetProximityIKOpSettings InSettings);
};

#undef UE_API
#undef LOCTEXT_NAMESPACE
