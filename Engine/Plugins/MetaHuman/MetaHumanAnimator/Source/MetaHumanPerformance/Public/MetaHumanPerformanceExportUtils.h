// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "Curves/RealCurve.h"
#include "Containers/EnumAsByte.h"
#include "GameFramework/Actor.h"

#include "FrameAnimationData.h"

#include "MetaHumanPerformanceExportUtils.generated.h"

#define UE_API METAHUMANPERFORMANCE_API

struct FAssetData;


UENUM()
enum class EPerformanceExportRange : uint8
{
	ProcessingRange        UMETA(DisplayName = "Processing Range"),
	WholeSequence          UMETA(DisplayName = "Whole Sequence")
};

UENUM()
enum class EPerformanceExportSkeleton : uint8
{
	PerformerSkeleton      UMETA(DisplayName = "Performer (SMPL-FN)", Tooltip = "Output the body on the SMPL-FN skeleton the body was solved as, shaped to the performer's proportions"),
	ExistingSkeleton	   UMETA(DisplayName = "Retarget", Tooltip = "Retarget onto a user-selected target skeleton via IK retargeting")
};

/** How to handle frames without solved body data during Animation Sequence export. */
UENUM()
enum class EBodyUnsolvedFrameBehavior : uint8
{
	/** Repeat the most recent successfully solved frame's bone transforms. */
	LastValidFrame    UMETA(DisplayName = "Last Valid Frame"),
	/** Use the skeleton's reference pose. */
	NeutralPose       UMETA(DisplayName = "Neutral Pose")
};

/////////////////////////////////////////////////////
// UMetaHumanPerformanceExportAnimationSettings

UCLASS(MinimalAPI, BlueprintType)
class UMetaHumanPerformanceExportAnimationSettings
	: public UObject
{
	GENERATED_BODY()

public:

	UMetaHumanPerformanceExportAnimationSettings()
		: bEnableHeadMovement(true)
		, bShowExportDialog(true)
		, bAutoSaveAnimSequence(true)
		, bFortniteCompatibility(true)
		, ExportRange(EPerformanceExportRange::WholeSequence)
		, bExportFace(true)
		, bRemoveRedundantCurveKeys(true)
	{}

	// Whether or not to enable the Head Movement in the exported Animation Sequence, default to true if head pose available
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	uint8 bEnableHeadMovement : 1;

	// Whether or not to show the export dialog allowing the user to select where to place the animation sequence, default to true
	UPROPERTY(BlueprintReadWrite, Category = "Export Settings")
	uint8 bShowExportDialog : 1;

	// Whether or not to auto save the generated animation sequence, default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	uint8 bAutoSaveAnimSequence : 1;

	// Whether or not to set the metadata tags required to make the generated animation sequence compatible with Fortnite characters, default to true
	// Currently this parameter is not exposed but could be in future.
	UPROPERTY()
	uint8 bFortniteCompatibility : 1;

	// The export range that will be used to generate the animation sequence, defaults to EPerformanceExportRange::WholeSequence
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	EPerformanceExportRange ExportRange;

	// Whether to export face animation (blendshape curves) into the animation sequence.
	// Disabled when the performance does not contain face animation data.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings",
			  meta = (EditCondition = "IsBodyTrackerEnabled()", EditConditionHides))
	uint8 bExportFace : 1;

	// Whether to export body animation (bone tracks) into the animation sequence.
	// Disabled when the performance does not contain body animation data. 
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", 
			  meta = (EditCondition = "IsBodyTrackerEnabled()", EditConditionHides))
	uint8 bExportBody : 1;

	// Which skeleton the body animation is baked onto.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings",
			  meta = (EditCondition = "IsBodyTrackerEnabled() && bExportBody", EditConditionHides))
	EPerformanceExportSkeleton ExportSkeleton = EPerformanceExportSkeleton::PerformerSkeleton;

	// The Skeleton or Skeletal Mesh to be used when recording the Animation Sequence
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", 
			  meta = (AllowedClasses = "/Script/Engine.Skeleton, /Script/Engine.SkeletalMesh", GetAssetFilter = "ShouldFilterTargetAsset", EditCondition = "(bExportFace && !bExportBody) || (bExportBody && ExportSkeleton == EPerformanceExportSkeleton::ExistingSkeleton)", EditConditionHides))
	TObjectPtr<UObject> TargetSkeletonOrSkeletalMesh;

	// The retargeter to use when exporting body anim onto an existing skeleton
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings",
			  meta = (EditCondition = "bExportBody && ExportSkeleton == EPerformanceExportSkeleton::ExistingSkeleton", EditConditionHides))
	TObjectPtr<class UIKRetargeter> BodyRetargeter;

	// How to handle frames without solved body data during export (excluded, unprocessed, dropped).
	// Hold Last Frame repeats the most recent solved frame; Reference Pose uses the skeleton rest pose.
	// Leading unsolved frames (before the first solved frame) always use Reference Pose.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings",
			  meta = (DisplayName = "Unsolved Frame Behavior", EditCondition = "IsBodyTrackerEnabled() && bExportBody", EditConditionHides))
	EBodyUnsolvedFrameBehavior BodyUnsolvedBehavior = EBodyUnsolvedFrameBehavior::LastValidFrame;

	// This defines how values between keys are calculated for curves
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings");
	TEnumAsByte<ERichCurveInterpMode> CurveInterpolation = ERichCurveInterpMode::RCIM_Linear;

	// Whether or not to remove redundant curve keys, default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings",
			  meta = (ScriptName = "remove_redundant_curve_keys;remove_redundant_keys"))
	uint8 bRemoveRedundantCurveKeys : 1;

	// The name of the level sequence. If bShowExportDialog is true the user will be able to select this value
	UPROPERTY(BlueprintReadWrite, Category = "Asset Placement")
	FString AssetName;

	// The package path where the animation sequence will be placed, if bShowExportDialog is true this option is ignored
	UPROPERTY(BlueprintReadWrite, Category = "Asset Placement")
	FString PackagePath;

	// The SMPL-FN skeletal mesh the body animation was solved as, shaped to the performer (populated by the
	// body tracker actor). Set automatically by the editor toolkit; when left empty, as by scripted callers,
	// it is built from the performance's body shape.
	UPROPERTY(Transient)
	TObjectPtr<class USkeletalMesh> SourceSkeletalMesh;

public:

	/** Returns the target Skeleton derived from TargetSkeletonOrSkeletalMesh */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Compatibility")
	UE_API USkeleton* GetTargetSkeleton() const;

	/**
	 * Checks if the Target Skeleton set in TargetSkeletonOrSkeletalMesh may have compatibility issues.
	 * The compatibility test will check if the the skeleton has all the requested curves and will return the missing curves in OutMissingCurvesInSkeleton.
	 */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Compatibility")
	UE_API bool IsTargetSkeletonCompatible(const TSet<FString>& InCurves, TArray<FString>& OutMissingCurvesInSkeleton) const;

	UFUNCTION()
	bool IsBodyTrackerEnabled() const;

	/** Asset picker filter for TargetSkeletonOrSkeletalMesh. When exporting body, only Skeletal Meshes are valid targets. */
	UFUNCTION()
	bool ShouldFilterTargetAsset(const FAssetData& InAssetData) const;

};

/////////////////////////////////////////////////////
// UMetaHumanPerformanceExportLevelSequenceSettings

UCLASS(MinimalAPI, BlueprintType)
class UMetaHumanPerformanceExportLevelSequenceSettings
	: public UObject
{
	GENERATED_BODY()

public:

	UMetaHumanPerformanceExportLevelSequenceSettings()
		: bShowExportDialog(true)
		, bExportVideoTrack(true)
		, bExportDepthTrack(false)
		, bExportAudioTrack(true)
		, bExportImagePlane(true)
		, bExportDepthMesh(false)
		, bExportCamera(true)
		, bApplyLensDistortion(false)
		, bMatchCameraAspectRatioToOriginalFootage(false)
		, bExportIdentity(true)
		, bExportControlRigTrack(true)
		, bEnableControlRigHeadMovement(true)
		, bExportTransformTrack(true)
		, bKeepFrameRange(true)
		, bEnableMetaHumanHeadMovement(true)
		, bRemoveRedundantKeys(true)
	{}


	// The package path where the level sequence will be placed. If bShowExportDialog is true the user will be able to able to select this value
	UPROPERTY(BlueprintReadWrite, Category = "Asset Placement")
	FString PackagePath;

	// The name of the level sequence. If bShowExportDialog is true the user will be able to select this value
	UPROPERTY(BlueprintReadWrite, Category = "Asset Placement")
	FString AssetName;

	// Whether or not to display to display a dialog to the user where the export options and path can be selected. Default to true
	UPROPERTY(BlueprintReadWrite, Category = "Export Settings")
	uint8 bShowExportDialog : 1;

	// Whether or not to export the video track. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Media Tracks")
	uint8 bExportVideoTrack : 1;

	// Whether or not to export the depth track, default to false
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Media Tracks")
	uint8 bExportDepthTrack : 1;

	// Whether or not to export the audio track, default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Media Tracks")
	uint8 bExportAudioTrack : 1;

	// Whether or not to export the image plane. Ignored if bExportVideoTrack is false. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", meta = (EditCondition = "bExportVideoTrack"))
	uint8 bExportImagePlane : 1;

	// Whether or not to export the depth mesh. Ignored if bExportDepthTrack is false. Default to false
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", meta = (EditCondition = "bExportDepthTrack"))
	uint8 bExportDepthMesh : 1;

	// Whether or not to export a camera that matches the one used in the Performance. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	uint8 bExportCamera : 1;

	// Whether or not camera lens distortion should be applied to exported camera
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", meta = (EditCondition = "bExportCamera"))
	uint8 bApplyLensDistortion : 1;
	
	// Whether or not to use the aspect ratio of the original camera footage for the exported camera. Default to false
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings", meta = (EditCondition = "bExportCamera"))
	uint8 bMatchCameraAspectRatioToOriginalFootage : 1;

	// Whether or not export the Identity mesh. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, DisplayName = "Export MetaHuman Identity", Category = "MetaHuman Identity Tracks")
	uint8 bExportIdentity : 1;

	// Whether or not to export the Control Rig track with baked data. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman Identity Tracks", meta = (EditCondition = "bExportIdentity"))
	uint8 bExportControlRigTrack : 1;

	// Whether or not to enable Head Movement using Control Rig.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman Identity Tracks", meta = (EditCondition = "bExportIdentity && bExportControlRigTrack"))
	uint8 bEnableControlRigHeadMovement : 1;

	// Whether or not to bake the animation data into the rigid transform track for the Identity actor. Default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman Identity Tracks", meta = (EditCondition = "bExportIdentity"))
	uint8 bExportTransformTrack : 1;

	// Whether or not to keep the frame range defined by the Processing Range. Disabling this will force the Level Sequence tracks to start at frame 0
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Range", meta = (EditCondition = "ExportRange == EPerformanceExportRange::ProcessingRange", DisplayAfter = "ExportRange"))
	uint8 bKeepFrameRange : 1;

	// Whether or not to enable the head movement switch in the Target MetaHuman
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman Tracks", DisplayName = "Enable MetaHuman Head Movement",
			  meta = (EditCondition = "TargetMetaHumanClass != nullptr", DisplayAfter = "TargetMetaHumanClass"))
	uint8 bEnableMetaHumanHeadMovement : 1;

	// Optional MetaHuman created as a spawnable in the exported Level Sequence
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MetaHuman Tracks", DisplayName = "Target MetaHuman Class")
	TObjectPtr<class UBlueprint> TargetMetaHumanClass;

	// The export range that will be used to generate the Level Sequence, defaults to EPerformanceExportRange::WholeSequence
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Range")
	EPerformanceExportRange ExportRange = EPerformanceExportRange::WholeSequence;

	// This defines how values between keys are calculated for curves
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	TEnumAsByte<ERichCurveInterpMode> CurveInterpolation = ERichCurveInterpMode::RCIM_Linear;

	// Whether or not to remove redundant keys, default to true
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Export Settings")
	uint8 bRemoveRedundantKeys : 1;
};

/////////////////////////////////////////////////////
// UMetaHumanPerformanceExportUtils

/**
 * Utility functions to export data from a Performance
 */
UCLASS(MinimalAPI)
class UMetaHumanPerformanceExportUtils
	: public UObject
{
	GENERATED_BODY()

public:

	/** Returns a UMetaHumanPerformanceExportAnimationSettings configured based on the given Performance */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Export Settings")
	static UE_API UMetaHumanPerformanceExportAnimationSettings* GetExportAnimationSequenceSettings(const class UMetaHumanPerformance* InPerformance);

	/** Returns a UMetaHumanPerformanceExportLevelSequenceSettings configured based on the given Performance */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Export Settings")
	static UE_API UMetaHumanPerformanceExportLevelSequenceSettings* GetExportLevelSequenceSettings(const class UMetaHumanPerformance* InPerformance);

	/** Exports an animation sequence from a Performance using the given settings */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Export")
	static UE_API class UAnimSequence* ExportAnimationSequence(class UMetaHumanPerformance* InPerformance, UMetaHumanPerformanceExportAnimationSettings* InExportSettings = nullptr);

	/** Exports a Level Sequence from a Performance using the given settings object */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Export")
	static UE_API class ULevelSequence* ExportLevelSequence(class UMetaHumanPerformance* InPerformance, UMetaHumanPerformanceExportLevelSequenceSettings* InExportSettings = nullptr);

	/**
	 * Bake Control Rig animation data of a particular frame from a Performance in the given Control Rig section.
	 * InBodyBoneTransforms are the frame's local bone transforms of the body the Control Rig drives, retargeted
	 * from the SMPL-FN body; null for a Control Rig without body bones.
	 * InHeadPoseFrameNumber is the frame whose head pose is keyed when InFrameNumber has none; INDEX_NONE for none.
	 */
	static UE_API void BakeControlRigAnimationData(class UMetaHumanPerformance* InPerformance, class UMovieSceneSequence* InSequence, int32 InFrameNumber, class UMovieSceneControlRigParameterSection* InControlRigSection, const FTransform& InReferenceFrameRootPose, ERichCurveInterpMode InCurveInterpolation = RCIM_Constant, class UControlRig* InRecordControlRig = nullptr, const FVector& InVisualizeMeshHeightOffset = FVector::ZeroVector, const TMap<FString, FTransform>* InBodyBoneTransforms = nullptr, int32 InHeadPoseFrameNumber = INDEX_NONE);

	/** Bake Transform animation data of a particular frame from a Performance in the given 3D Transform section */
	static UE_API void BakeTransformAnimationData(class UMetaHumanPerformance* InPerformance, class UMovieSceneSequence* InSequence, int32 InFrameNumber, class UMovieScene3DTransformSection* InTransformSection, ERichCurveInterpMode InCurveInterpolation = RCIM_Constant, const FTransform& InOffsetTransform = FTransform::Identity, const FVector& InVisualizeMeshHeightOffset = FVector::ZeroVector);

	/** Enables or disables the HeadControlSwitch in the given control rig track */
	static UE_API void SetHeadControlSwitchEnabled(class UMovieSceneControlRigParameterTrack* InControlRigTrack, bool bInEnableHeadControl);

	static UE_API bool CanExportFaceAnimation(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportBodyAnimation(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportHeadMovement(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportVideoTrack(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportDepthTrack(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportAudioTrack(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportIdentity(const class UMetaHumanPerformance* InPerformance);
	static UE_API bool CanExportLensDistortion(const class UMetaHumanPerformance* InPerformance);

	/** Calculates the global transform of a bone in a given reference skeleton. Returns false if the requested bone was not found in the Skeleton */
	static UE_API bool GetBoneGlobalTransform(const class USkeleton* InSkeleton, const FName& InBoneName, FTransform& OutTransform);

private:

	/** Function used to record the given ControlRig controls in the section for the given frame number */
	static UE_API void RecordControlRigKeys(class UMovieSceneControlRigParameterSection* InSection, FFrameNumber InFrameNumber, class UControlRig* InControlRig, ERichCurveInterpMode InCurveInterpolation = RCIM_Constant);

	/** Function used to record the animation sequence once the new Animation Sequence asset is created */
	static UE_API bool RecordAnimationSequence(const TArray<UObject*>& InNewAssets, class UMetaHumanPerformance* InPerformance, UMetaHumanPerformanceExportAnimationSettings* InExportSettings);

	static UE_API void PromptBodyCompatibilitySkeleton(USkeleton* InBodySkeleton);

	struct FBakeControlRigTrackParams
	{
		class UMetaHumanPerformance* Performance = nullptr;
		class UMetaHumanPerformanceExportLevelSequenceSettings* ExportSettings = nullptr;
		TRange<FFrameNumber> ProcessingRange;
		ULevelSequence* LevelSequence = nullptr;
		UClass* ControlRigClass = nullptr;
		FGuid Binding;
		UObject* ObjectToBind = nullptr;
		bool bEnableHeadMovementSwitch = false;

		/** For a body Control Rig: the body's local bone transforms, one map per entry of the performance's animation data */
		const TArray<TMap<FString, FTransform>>* BodyBoneTransforms = nullptr;
	};

	/** Internal helper function to bake the Animation data from a MetaHuman Performance into a Control Rig Track */
	static UE_API void BakeControlRigTrack(const FBakeControlRigTrackParams& InParams);
	
	/** Apply neutral pose calibration */
	static UE_API bool ApplyNeutralPoseCalibration(const UMetaHumanPerformance* InPerformance, const int32 InFrameNumber, FFrameAnimationData& InOutAnimationFrame);
};

#undef UE_API
