// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MetaHumanPerformanceExportUtils.h"

#include "MetaHumanAnimatorScriptingExportTypes.generated.h"

class UAnimSequence;
class UIKRetargeter;

/**
 * Options for ExportPerformanceAnimationSequence. Pass {} to accept every default; do not substitute 0 for an
 * omitted numeric field. Every field is optional. Defaults recreate the editor's Animation Sequence export: saved
 * beside the Performance as AS_<name>, processing range, face curves with head movement, redundant keys
 * collapsed, bound to the default skeleton (face archetype, or the performer skeleton when body is exported).
 */
USTRUCT(BlueprintType)
struct FMetaHumanPerformanceAnimationExportOptions
{
	GENERATED_BODY()

	/** Content folder for the new Animation Sequence, as a long package path such as /Game/Animations. Default: empty, which saves beside the Performance asset itself. Either use the default or ask the user. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	FString AssetPath;

	/** Name of the new Animation Sequence asset. Default: empty, which uses AS_ followed by the Performance name. Either use the default or ask the user. Fails AssetExists if the Animation Sequence or, for performer-skeleton body export, its SK_ companion mesh collides; never overwrites or renames. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	FString AssetName;

	/** Which frames to bake. Default: ProcessingRange, the frame range the performance was processed on. WholeSequence bakes every frame of the source footage, including frames that were never processed (those bake as empty curve gaps). */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	EPerformanceExportRange ExportRange = EPerformanceExportRange::ProcessingRange;

	/** Bake solved face blendshape curves. Default: true. Set false only for a body-only bake, together with bExportBody true; face and body cannot both be off (the call fails NothingToExport). A requested face export that fails never silently produces a body-only asset; the call fails instead. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	bool bExportFace = true;

	/** Also bake solved body bone tracks. Default: false. Requires the performance to contain processed body data; if body data is missing or the body export fails, the call fails instead of silently producing an asset without body tracks. The first body export onto a skeleton not already registered compatible may show a one-time editor prompt about skeleton compatibility; either answer produces the same animation. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	bool bExportBody = false;

	/** Write head movement into the head control curves of the exported sequence. Default: true when the performance has solved head poses. Has no effect when the performance head movement mode is Disabled, or when bExportFace is false (head movement is written by the face pass). When this flag is false (with face on) the head curves are still written but the head-movement switch curve is keyed 0. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	bool bEnableHeadMovement = true;

	/** Collapse runs of identical curve keys after baking. Default: true, matching the editor export. Set false only when downstream tooling needs every frame keyed explicitly. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	bool bRemoveRedundantCurveKeys = true;

	/** Skeleton or Skeletal Mesh to bind the sequence to. Default: null uses the face archetype for face-only or the performer skeleton for body export. With bExportBody this must be a Skeletal Mesh; a Skeleton fails InvalidTargetSkeleton. Face curves use their names regardless of binding; head movement requires a head bone on the bound skeleton. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	TObjectPtr<UObject> TargetSkeletonOrSkeletalMesh = nullptr;

	/** IK Retargeter for body export onto TargetSkeletonOrSkeletalMesh. Default: null loads the body tracker's standard MetaHuman retargeter. Pass your own for other skeletons; failure to resolve one returns MissingBodyRetargeter. Ignored for face-only or performer-skeleton body exports. */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Performance Export")
	TObjectPtr<UIKRetargeter> BodyRetargeter = nullptr;
};

UENUM(BlueprintType)
enum class EMetaHumanPerformanceAnimationExportErrorCode : uint8
{
	/** No error. */
	None,
	/** Performance was null. Pass a valid, loaded asset. */
	InvalidPerformance,
	/** No solved face animation in the export range. Process the performance first. */
	NoProcessedFrames,
	/** bExportBody requested but no solved body. Process body tracking, or retry with bExportBody false. */
	NoBodyData,
	/** Body tracker plugin is not enabled. Enable it, or retry with bExportBody false. */
	BodyTrackerUnavailable,
	/** AssetPath or AssetName is invalid. ErrorMessage names the field. */
	InvalidOutputPath,
	/** Destination occupied by the Animation Sequence or, for performer-skeleton body export, its SK_ companion mesh. Never overwrites or auto-renames. Retry with a different AssetName, or delete the existing destination first. */
	AssetExists,
	/** Default skeleton could not be resolved (face archetype missing, or no body source-mesh shape). Escalate; project content may be incomplete. Distinct from InvalidTargetSkeleton (bad caller target) and MissingBodyRetargeter (no IK asset). */
	MissingTargetSkeleton,
	/** Engine export or post-export verification failed. ErrorMessage has log detail. Nothing was saved. */
	ExportFailed,
	/** Created but could not save. Partial asset deleted; destination empty. Fix the cause and retry unchanged. */
	SaveFailed,
	/** TargetSkeletonOrSkeletalMesh is not a Skeleton or Skeletal Mesh, resolves to no skeleton, or is a Skeleton while bExportBody requires a Skeletal Mesh. ErrorMessage names the case. */
	InvalidTargetSkeleton,
	/** A body retarget was requested but no IK retargeter could be resolved: BodyRetargeter was null and the body tracker's default failed to load. */
	MissingBodyRetargeter,
	/** bExportFace and bExportBody are both false, so nothing would be baked. Set at least one true. */
	NothingToExport
};

USTRUCT(BlueprintType)
struct FMetaHumanPerformanceAnimationExportResult
{
	GENERATED_BODY()

	/** True when the Animation Sequence was created, baked, verified, and saved. False means ErrorCode, ErrorMessage, and NextAction carry the classified failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	bool bCompleted = false;

	/** Classified failure reason. Branch on this value, not on ErrorMessage text. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	EMetaHumanPerformanceAnimationExportErrorCode ErrorCode = EMetaHumanPerformanceAnimationExportErrorCode::None;

	/** Human-readable failure detail: what failed and, when a specific field is at fault, which one. Empty on success. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	FString ErrorMessage;

	/** Concrete recovery instruction for the failure. Empty on success. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	FString NextAction;

	/** The created Animation Sequence asset. Null on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	TObjectPtr<UAnimSequence> AnimationSequence = nullptr;

	/** Authoritative object path read from the created asset. Use this path; do not reconstruct it. Empty on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	FString AnimationSequencePath;

	/** Number of frames baked into the sequence. 0 on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	int32 ExportedFrameCount = 0;

	/** True when face blendshape curves were baked into the sequence (Options.bExportFace honored and verified). False on a body-only export and on failure. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	bool bFaceExported = false;

	/** True when body bone tracks were baked and verified. False when body was not requested or on failure. Performer-skeleton body export also saves a companion SK_<name> mesh; retargeted export does not. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Performance Export")
	bool bBodyExported = false;
};
