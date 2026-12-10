// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MetaHumanAnimatorScriptingTypes.h"
#include "MetaHumanIdentityPose.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "MetaHumanAnimatorScriptingIdentityTypes.generated.h"

class UMetaHumanIdentity;

/**
 * Stage of the MetaHuman Identity pipeline described by one gate ledger row.
 *
 * The pipeline is a linear chain as far as AutoRigged: Components, then TrackedNeutral, then ConformedFace, then
 * AutoRigged. TeethReady then depends only on AutoRigged, and teeth are optional.
 *
 * PerformanceReady is not a sibling of TeethReady but the last stage of all, because the predictive solvers are trained
 * against the rig's current DNA and any verb that rewrites that DNA discards them. Both GenerateIdentityRig and
 * FitIdentityTeeth rewrite it, so either one clears an already-satisfied PerformanceReady and leaves
 * PrepareIdentityForPerformance to be called again. Fit teeth before preparing performance, never after.
 *
 * Declaration order therefore does not imply dependency order. Read each row's BlockingReason for the authoritative
 * precondition instead of inferring one from the order of these entries.
 */
UENUM(BlueprintType)
enum class EMetaHumanIdentityGateStage : uint8
{
	/** Face component and a neutral pose with valid source data exist. Produced by CreateIdentityFromFootage or CreateIdentityFromMesh. */
	Components,

	/** The neutral pose has at least one promoted frame with valid tracked contour data. Produced by PromoteAndTrackFrame, or PromoteAndTrackCameraFrame for a mesh. */
	TrackedNeutral,

	/** The template mesh has been fitted to the tracked neutral data. Produced by ConformIdentityFace. */
	ConformedFace,

	/** A rig has been generated for the conformed face. Produced by GenerateIdentityRig. */
	AutoRigged,

	/**
	 * Predictive solver data required by MetaHuman Performance exists. Produced by PrepareIdentityForPerformance, and
	 * discarded again by any later GenerateIdentityRig or FitIdentityTeeth call, because those rewrite the DNA the solvers
	 * were trained against.
	 */
	PerformanceReady,

	/**
	 * A rig-produced DNA buffer and a teeth pose both exist. Produced by GenerateIdentityRig automatically when the teeth
	 * pose has tracked data, or by FitIdentityTeeth. Read this as "teeth were plausibly fitted" rather than as proof: the
	 * engine exposes no flag that distinguishes teeth-fitted DNA from DNA that skipped fitting.
	 */
	TeethReady
};

/**
 * One derived gate in the MetaHuman Identity pipeline.
 * A gate is recomputed from the asset on every call and is never persisted workflow state, so it is always valid to
 * resume an identity that was partially built by a previous session or by the editor UI.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityGate
{
	GENERATED_BODY()

	/** The pipeline stage this row describes. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	EMetaHumanIdentityGateStage Stage = EMetaHumanIdentityGateStage::Components;

	/** True when this stage is complete on the inspected asset. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	bool bSatisfied = false;

	/** True when another tool call by the caller can satisfy this stage. False means a user or owner action is required. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	bool bCallerFixable = false;

	/** Empty when bSatisfied is true. Otherwise it names the first unmet precondition and the exact next verb to call. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	FString BlockingReason;

	/** True when satisfying this stage consumes an external cloud service or quota rather than local compute only. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	bool bExternallyCosted = false;
};

/**
 * Outcome of a successful MetaHuman Identity mutation.
 *
 * This payload is only present when the call succeeds. On failure the call reports a single classified error string
 * containing the bracketed error label, the failing condition, and the recovery action, because the framework does not
 * return this payload alongside an error.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityMutationResult
{
	GENERATED_BODY()

	/** The identity the operation acted on. Creation returns the newly created asset so it can be passed to the next pipeline verb. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TObjectPtr<UMetaHumanIdentity> Identity;

	/**
	 * Object path of Identity.
	 *
	 * It earns its place on the creation verbs, which derive the asset name when the caller does not supply one, making
	 * this the only record of where the asset actually landed. The mutating verbs report it too so that any result can be
	 * named back to the user without resolving the reference.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	FString IdentityAssetPath;

	/**
	 * Post-operation gate ledger, recomputed from the asset: Components, TrackedNeutral, ConformedFace, AutoRigged,
	 * PerformanceReady, TeethReady. Read it to decide the next verb.
	 *
	 * Rows are emitted in that fixed order, which is not a dependency order past AutoRigged. Each unsatisfied row names
	 * its own blocking precondition and the exact verb that clears it, so act on BlockingReason rather than on position.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TArray<FMetaHumanIdentityGate> GateLedger;

	/**
	 * Empty on a clean success.
	 *
	 * When set, the operation succeeded and this payload is valid, but the engine reported a non-fatal condition worth
	 * showing the user. Report it and continue the pipeline; never treat it as a failure and never retry because of it.
	 * Some engine steps report a warning code through the same channel as errors, so the distinction is made here rather
	 * than left for the caller to infer.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	FString Warning;
};

/**
 * What an identity's face was built from.
 */
UENUM(BlueprintType)
enum class EMetaHumanIdentitySourceKind : uint8
{
	/** No face component or no pose yet, so the source is not established. */
	None,

	/** Built from footage. Frames must be promoted and tracked before the face can be conformed. */
	Footage,


	/** A pose exists but its capture data is neither footage nor a mesh, so no pipeline route is known for it. */
	Unknown,

	/** Built from a Static or Skeletal Mesh. Camera frames must be promoted and tracked before the face can be conformed. */
	Mesh
};

/** One pose on the inspected identity, with the frame counts that decide whether it has enough data to solve. */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityPoseSummary
{
	GENERATED_BODY()

	/** Which pose this row describes. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	EIdentityPoseType PoseType = EIdentityPoseType::Invalid;

	/** Number of frames promoted on this pose, tracked or not. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	int32 PromotedFrameCount = 0;

	/**
	 * Number of promoted frames carrying valid tracked contour data, which is the count that matters to the solve.
	 *
	 * A pose with promoted frames but zero tracked frames is the signature of frames promoted without tracking, and it
	 * blocks conforming just as surely as having no frames at all.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	int32 TrackedFrameCount = 0;
};

/**
 * Read-only derived facts about an existing MetaHuman Identity.
 *
 * This reports where an identity stands; it changes nothing, mints no handle, and establishes no active state. It exists
 * for resuming an identity this session did not build, since every other verb reports a ledger only after mutating.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityInspectionResult
{
	GENERATED_BODY()

	/**
	 * The gate ledger, recomputed from the asset. Rows are emitted in a fixed order that is not a dependency order past
	 * AutoRigged; act on each row's BlockingReason, which names the unmet precondition and the exact verb that clears it.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TArray<FMetaHumanIdentityGate> GateLedger;

	/** What the face was built from. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	EMetaHumanIdentitySourceKind SourceKind = EMetaHumanIdentitySourceKind::None;

	/** One row per pose on the face component, in the order the asset holds them. Empty when no face component exists. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TArray<FMetaHumanIdentityPoseSummary> Poses;
};

/**
 * Output options for PromoteAndTrackFrame.
 *
 * Pass {} to use defaults. Never substitute 0 for an omitted numeric field; zero may be meaningful or invalid.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityFrameTrackingOptions
{
	GENERATED_BODY()

	/** Request the tracked-point overlay image for visual verification of the tracking result. Default: false. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	bool bIncludeOverlayImage = false;

	/** Hard upper bound on overlay pixels. Default: 2073600, which is 1920x1080. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	int32 MaxOverlayPixels = 2073600;

	/** Hard upper bound on encoded overlay bytes. Default: 4194304, which is 4 MiB. A partial image is never returned. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	int32 MaxOverlayEncodedBytes = 4194304;
};

/** How a camera frame of a mesh-based pose is lit when it is rendered, as the MetaHuman Identity editor's lighting modes. */
UENUM(BlueprintType)
enum class EMetaHumanIdentityCameraLighting : uint8
{
	/** The mesh's colours without lighting. The editor's choice for tracking a textured mesh. */
	Unlit,

	/** Lit by a default directional light and sky light, not the editor's preview lighting. */
	Lit,

	/** The default lighting on a plain grey surface, without the mesh's textures. */
	LightingOnly
};

/**
 * The camera a camera frame of a mesh-based pose is rendered from, at 2048x2048 pixels.
 *
 * Pass {} for the automatic front view. Never substitute 0 for an omitted numeric field.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityCameraView
{
	GENERATED_BODY()

	/**
	 * Default: true. When true, Location and Rotation are ignored, and the camera frames the mesh from the front: from
	 * +Y looking along -Y, the direction a MetaHuman faces. A mesh taller than 60 cm is taken as a body, and the top
	 * 30 cm, its head, is framed. Pass false with an explicit Location and Rotation for a mesh facing elsewhere, or for
	 * a view other than the front.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	bool bAutomatic = true;

	/** The camera's position in centimetres, with the mesh at the origin. Used when bAutomatic is false. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	FVector Location = FVector::ZeroVector;

	/** The camera's rotation in degrees. Yaw -90 looks along -Y. Used when bAutomatic is false. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	FRotator Rotation = FRotator(0.0, -90.0, 0.0);

	/** Horizontal field of view in degrees, greater than 0 and at most 170. Default: 45. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	float FieldOfView = 45.0f;

	/** Default: Unlit. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	EMetaHumanIdentityCameraLighting Lighting = EMetaHumanIdentityCameraLighting::Unlit;

	/** Fixed exposure as EV100. Unset uses the editor viewport's default exposure. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Identity")
	TOptional<float> EV100;
};

/** Outcome of a successful PromoteAndTrackFrame or PromoteAndTrackCameraFrame call. */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityFrameResult
{
	GENERATED_BODY()

	/** The shared mutation payload, including the recomputed gate ledger. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	FMetaHumanIdentityMutationResult Base;

	/**
	 * The source footage frame number supplied by the caller. This is not an index into the promoted-frame array. -1 for
	 * a camera frame, which has no footage frame.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	int32 FrameNumber = 0;

	/**
	 * For a camera frame, the camera it was rendered from, with bAutomatic false and the Location, Rotation and EV100
	 * used, so the same view can be passed again. Unset for a footage frame.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TOptional<FMetaHumanIdentityCameraView> CameraView;

	/** Index of the created promoted frame within the pose's promoted-frame array. This is not a footage frame number. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	int32 PromotedFrameIndex = INDEX_NONE;

	/**
	 * The tracked-point overlay, returned inline and never written to disk.
	 *
	 * The frame is drawn with the dense solve curves on top - brows, eyelids, irises, nose, nasolabial folds, lips, chin -
	 * as green lines carrying a yellow dot per tracked point. If the track has no drawable overlay curves, the overlay is 
	 * omitted and OverlayReason explains why. The promoted frame and tracking result remain valid.
	 *
	 * Curves following the features mean a good track. Scrambled or off-face curves are the cue to promote a different
	 * frame. Points that bunch or straggle mark a partial slip, and a curve collapsed to a magenta square always means that
	 * feature tracked defectively.
	 *
	 * The frame may be downscaled to respect MaxOverlayPixels.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	TOptional<FToolsetImage> OverlayImage;

	/** Required whenever OverlayImage is not present. It names why the overlay is absent. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	FString OverlayReason;

	/** True when tracking produced contour data on the promoted frame, which is what makes the frame usable by the solve. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Identity")
	bool bHasValidContourData = false;
};

