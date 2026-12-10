// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/////////////////////////////////////////////////////
// UMetaHumanIdentityPose

#include "Misc/EnumRange.h"
#include "Engine/EngineTypes.h"
#include "Textures/SlateIcon.h"
#include "CaptureData.h"

#include "SequencedImageTrackInfo.h"

#include "MetaHumanIdentityPose.generated.h"

#define UE_API METAHUMANIDENTITY_API

UENUM()
enum class EIdentityPoseType : uint8
{
	Invalid = 0,
	Neutral,
	Teeth,
	Custom,
	Count UMETA(Hidden)
};

ENUM_RANGE_BY_COUNT(EIdentityPoseType, EIdentityPoseType::Count);

DECLARE_MULTICAST_DELEGATE_OneParam(FOnCaptureDataChanged, bool bInResetRanges)

/**
 * A Pose describes the appearance of the MetaHuman Identity in some way. It could be a mesh or footage showing the
 * Identity's teeth or its neutral expression.
 */
	UCLASS(MinimalAPI, BlueprintType, HideCategories = ("Preview"))
	class UMetaHumanIdentityPose
	: public UObject
{
	GENERATED_BODY()

public:
	/** Utility function to convert the EIdentityPoseType to a FString */
	static UE_API FString PoseTypeAsString(EIdentityPoseType InPoseType);

	UE_API UMetaHumanIdentityPose();

	/** Returns an icon that represents this pose */
	UE_API FSlateIcon GetPoseIcon() const;

	/** Returns an tooltip for this pose */
	UE_API FText GetPoseTooltip() const;

	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Target")
	UE_API void SetCaptureData(class UCaptureData* InCaptureData);

	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Target")
	UE_API class UCaptureData* GetCaptureData() const;

	/** Returns true if the capture is initialized */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Target")
	UE_API bool IsCaptureDataValid() const;

	/**
	 * @brief Creates a new promoted frame suitable for this pose.
	 *	The type of the promoted frame will be based on PromotedFrameClass.
	 *	It also sets the default tracker for the frame to be the same as DefaultTracker.
	 *
	 * @param OutPromotedFrameIndex The index of the newly created promoted frame in the internal array
	 * @return A new UMetaHumanIdentityPromotedFrame based on PromotedFrameClass
	 */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Frame Promotion")
	UE_API UMetaHumanIdentityPromotedFrame* AddNewPromotedFrame(int32& OutPromotedFrameIndex);

	/** Removes the given promoted frame from this pose */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Frame Promotion")
	UE_API void RemovePromotedFrame(UMetaHumanIdentityPromotedFrame* InPromotedFrame);

	FOnCaptureDataChanged& OnCaptureDataChanged()
	{
		return OnCaptureDataChangedDelegate;
	}

	/** Returns true iff the default tracker is a valid object that is ready to track */
	UE_API bool IsDefaultTrackerValid() const;

	/** Returns all Promoted Frames that contain contour data */
	UE_API TArray<class UMetaHumanIdentityPromotedFrame*> GetAllPromotedFramesWithValidContourData() const;

	/** If front view is set, returns promoted frames with valid contours with front view as first entry */
	UE_API TArray<class UMetaHumanIdentityPromotedFrame*> GetValidContourDataFramesFrontFirst() const;

	/** Returns the promoted frame tagged as front view */
	UE_API UMetaHumanIdentityPromotedFrame* GetFrontalViewPromotedFrame() const;

	/** Returns the head alignment transform for a given promoted frame */
	UE_API const FTransform& GetHeadAlignment(int32 InFrameIndex = 0);

	/**
	 * Sets the head alignment transform for a promoted frame.
	 * If InFrameIndex is not specified, sets the same transform to all promoted frames
	 */
	UE_API void SetHeadAlignment(const FTransform& InTransform, int32 InFrameIndex = INDEX_NONE);

	/** Sets the default tracker based on the PoseType. Only changes it DefaultTracker is not currently set */
	UFUNCTION(BlueprintCallable, Category = "MetaHuman|Trackers")
	UE_API void LoadDefaultTracker();

	/** Adds or destroys the capture data scene component depending if it has valid capture data */
	UE_API void UpdateCaptureDataSceneComponent();

	/** Update the capture data config name */
	UE_API void UpdateCaptureDataConfigName();

	/** List of all RGB cameras (views) in the footage capture data */
	TArray<TSharedPtr<FString>> CameraNames;

public:
	// UObject Interface
	UE_API virtual void PostLoad() override;
	UE_API virtual void PostInitProperties() override;

#if WITH_EDITOR
	UE_API virtual void PreEditChange(FEditPropertyChain& InPropertyAboutToChange) override;
	UE_API virtual void PostEditChangeProperty(struct FPropertyChangedEvent& InPropertyChangedEvent) override;
	UE_API virtual void PostTransacted(const FTransactionObjectEvent& InTransactionEvent) override;
#endif

public:
	/** The display name of the pose. This can be edited for custom poses */
	UPROPERTY(EditAnywhere, Category = "Pose", meta = (EditCondition = "PoseType == EIdentityPoseType::Custom"))
	FText PoseName;

	/** The type this pose represents */
	UPROPERTY(BlueprintReadWrite, Category = "Pose")
	EIdentityPoseType PoseType;

	/** Whether or not to use the data driven approach to fit the eyes in the template mesh */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pose", DisplayName = "Use Data Driven Eyes", meta = (EditCondition = "PoseType == EIdentityPoseType::Neutral"))
	bool bFitEyes;

	/** The transform for the pose if changed in the viewport */
	UPROPERTY(EditAnywhere, Category = "Pose")
	FTransform PoseTransform;

	/** The default tracker that should be used for tracking a Promoted Frame of this pose. This can still be customized in a per-frame basis */
	UPROPERTY(EditAnywhere, Category = "Trackers")
	TObjectPtr<class UMetaHumanFaceContourTrackerAsset> DefaultTracker; // TODO: We need a common interface for trackers

	/** The class the defines the Promoted Frame type for this pose */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Frame Promotion")
	TSubclassOf<class UMetaHumanIdentityPromotedFrame> PromotedFrameClass;

	/** The array of Promoted Frames for this pose */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Instanced, Category = "Frame Promotion", meta = (EditFixedOrder))
	TArray<TObjectPtr<class UMetaHumanIdentityPromotedFrame>> PromotedFrames;

	/** The scene component that represents the capture data for this pose */
	UPROPERTY(VisibleAnywhere, Category = "Preview")
	TObjectPtr<class USceneComponent> CaptureDataSceneComponent;

	/** Additional offset depth translation for the teeth */
	UPROPERTY(EditAnywhere, Category = "Pose", DisplayName = "Manual Teeth Depth Offset", meta = (EditCondition = "PoseType == EIdentityPoseType::Teeth",
		ToolTip = "Unit: cm",
		ClampMin = "-1.0", ClampMax = "1.0",
		UIMin = "-1.0", UIMax = "1.0"))
	float ManualTeethDepthOffset;

private:
	UE_API void NotifyCaptureDataChanged(bool bInResetRanges);
	UE_API void NotifyPoseTransformChanged();

	UE_API void HandleCaptureDataChanged(bool bInResetRanges);
	UE_API void HandleCaptureDataSceneComponentTransformChanged();

	UE_API void RegisterCaptureDataInternalsChangedDelegate();
	UE_API void RegisterCaptureDataSceneComponentTransformChanged();

	UE_API void UpdateRateMatchingDropFrames();

	TArray<FFrameRange> RateMatchingDropFrameRanges;

private:

	/** Delegated called when the capture data associated with the Pose changes */
	FOnCaptureDataChanged OnCaptureDataChangedDelegate;

	/** Source data for this pose, this could be a mesh or footage */
	UPROPERTY(EditAnywhere, Category = "Target")
	TObjectPtr<class UCaptureData> CaptureData;
	
	/** A cached check on if capture data is valid */
	bool bIsCaptureDataValid = false;

	/** Display name of the config to use with the capture data */
	UPROPERTY(VisibleAnywhere, Transient, Category = "Target")
	FString CaptureDataConfig;

	/** The value of timecode alignment used previously (used to detect when timecode alignment changes between particular modes) */
	ETimecodeAlignment PreviousTimecodeAlignment = ETimecodeAlignment::None;

	/** The value of camera used previously (used to detect when camera changes) */
	FString PreviousCamera;

public:

	/** Name of camera (view) in the footage capture data to use for display and processing */
	UPROPERTY(EditAnywhere, Category = "Target")
	FString Camera;

	/** Controls alignment of media tracks via their timecode */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target")
	ETimecodeAlignment TimecodeAlignment = ETimecodeAlignment::Relative;

	/** Automatically calculate an appropriate depth threshold for the footage */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target")
	bool bAutoDepthThreshold = true;

	/** Manually specified depth threshold. Depth values greater than this threshold will be ignored. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Target", meta = (EditCondition = "!bAutoDepthThreshold"))
	float DepthThreshold = 80;

	/** Determine if specified frame is valid, ie has RGB and depth data, not excluded etc */
	enum class ECurrentFrameValid : uint8
	{
		Valid = 0,
		Invalid_NoCaptureData,
		Invalid_NoFootage,
		Invalid_NoRGBOrDepth,
		Invalid_Excluded,
	};

	UE_API ECurrentFrameValid GetIsFrameValid(int32 InFrameNumber) const;
	UE_API ECurrentFrameValid GetIsFrameValid(int32 InFrameNumber, const TRange<FFrameNumber>& InProcessingFrameRange, const TMap<TWeakObjectPtr<UObject>, TRange<FFrameNumber>>& InMediaFrameRanges) const;

	UE_API TArray<FFrameRange> GetRateMatchingExcludedFrameRanges() const;
};

#undef UE_API
