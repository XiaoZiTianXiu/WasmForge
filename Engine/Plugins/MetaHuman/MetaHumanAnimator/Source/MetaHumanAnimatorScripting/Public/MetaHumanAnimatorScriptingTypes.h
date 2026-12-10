// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "Math/Vector2D.h"
#include "MetaHumanIdentityPose.h"

#include "MetaHumanAnimatorScriptingTypes.generated.h"


/** Whether a MetaHuman Performance can be processed now, and why not. */
USTRUCT(BlueprintType)
struct FMetaHumanPerformanceProcessingReadiness
{
	GENERATED_BODY()

	/** Whether processing can start, as the Performance editor's Process button is enabled. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanProcess = false;

	/**
	 * Why processing cannot start, as the Process button's tooltip says it: the first unmet requirement, for example a
	 * missing Footage Capture Data, Identity or audio. Properties it names ("in the Details panel") are properties of
	 * the Performance. Empty when bCanProcess is true.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	FString Reason;
};

/** The solved head pose of one frame of a MetaHuman Performance. */
USTRUCT(BlueprintType)
struct FMetaHumanPerformanceHeadPose
{
	GENERATED_BODY()

	/** Animation frame index, as GetAnimationData counts frames: 0 is the first frame of the Performance's animation. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	int32 FrameNumber = 0;

	/** Whether the frame has a solved head pose; frames that were not processed, or failed to solve, have none. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bIsValid = false;

	/**
	 * The head's transform as solved, in the reference camera's space, translation in centimeters: the value an
	 * Animation Sequence export writes as the Head_InRefCameraSpace channel, before the head movement reference frame
	 * is applied. For audio solves, the generated head motion. Identity when bIsValid is false.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	FTransform Transform = FTransform::Identity;
};

/** What a MetaHuman Performance can export now, as the export options the Performance editor enables. */
USTRUCT(BlueprintType)
struct FMetaHumanPerformanceExportCapabilities
{
	GENERATED_BODY()

	/** It has solved face animation. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportFaceAnimation = false;

	/** It has solved body animation. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportBodyAnimation = false;

	/** It has at least one frame with a solved head pose. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportHeadMovement = false;

	/** A Level Sequence export can include the footage video (footage input with an image sequence). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportVideoTrack = false;

	/** A Level Sequence export can include the depth footage (depth input with a depth sequence). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportDepthTrack = false;

	/** A Level Sequence export can include the audio. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportAudioTrack = false;

	/** A Level Sequence export can include the Identity (depth input with an Identity whose Face has a valid conformal rig). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportIdentity = false;

	/** A Level Sequence export can include the camera's lens distortion (footage input with a camera calibration). */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bCanExportLensDistortion = false;
};

/** A part of a MetaHuman Identity, as its parts tree lists it. */
UENUM(BlueprintType)
enum class EMetaHumanAnimatorIdentityPart : uint8
{
	Face,
	Body
};

/**
 * A marker curve, or a single key point, on a promoted frame of a MetaHuman Identity pose: what tracking found and
 * the conforming (solve) uses, as the Identity editor's markers outliner lists it.
 */
USTRUCT(BlueprintType)
struct FMetaHumanIdentityMarkerCurve
{
	GENERATED_BODY()

	/** The curve's name, as SetMarkerCurveState and SetMarkerCurvePoints take it, e.g. "crv_lip_upper_outer_l". */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	FString Name;

	/** Whether the curve is used for conforming. A key point is active when any curve that starts or ends at it is. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bActive = false;

	/** Whether the curve is shown in the editor's viewport. A key point is visible when any curve that starts or ends at it is. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bVisible = false;

	/** Whether this is a single key point (one control point) rather than a curve. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bIsKeyPoint = false;

	/** The key point the curve starts at; empty for a key point and for curves without one. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	FString StartKeyPoint;

	/** The key point the curve ends at; empty for a key point and for curves without one. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	FString EndKeyPoint;

	/**
	 * The points a user drags in the editor, in image pixels, excluding the start and end key points (each a curve of
	 * its own). SetMarkerCurvePoints takes the same number of positions.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	TArray<FVector2D> ControlPoints;

	/** Whether the curve was edited by hand since it was last tracked. */
	UPROPERTY(BlueprintReadOnly, Category = "MetaHuman Animator")
	bool bManuallyModified = false;
};

/**
 * Where a creating function puts its new asset: a content folder and an asset name. Pass {} or empty strings to use
 * the function's defaults.
 */
USTRUCT(BlueprintType)
struct FMetaHumanAnimatorOutputLocation
{
	GENERATED_BODY()

	/**
	 * Content folder for the new asset, as a long package path. Default: empty, which saves beside the source asset
	 * (the footage, or the sound wave). Use the default unless the user specifies an override; otherwise ask before
	 * choosing another folder. Invalid explicit values fail [InvalidParams:PackagePath].
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Animator")
	FString PackagePath;

	/**
	 * Name of the new asset. Default: empty, which derives the name from the source asset: ID_<FootageName> for an
	 * Identity, with a numeric suffix added if that name is taken, and PERF_<SourceName> for a Performance, which fails
	 * [InvalidParams:AssetName] if that name is taken. Use the default unless the user specifies an override; otherwise
	 * ask before choosing another name. A supplied name is treated as exact, so it is rejected rather than silently
	 * renamed if something already occupies it: [InvalidParams:AssetNameInUse] for an Identity, [InvalidParams:AssetName]
	 * for a Performance.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MetaHuman Animator")
	FString AssetName;
};