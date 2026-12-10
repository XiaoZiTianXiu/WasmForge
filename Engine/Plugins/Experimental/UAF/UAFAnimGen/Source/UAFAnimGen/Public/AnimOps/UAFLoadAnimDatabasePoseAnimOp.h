// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimTypes.h"
#include "Notify/UAFAnimNotify.h"
#include "Templates/SubclassOf.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"
#include "Notify/UAFNotifyDispatchEntry.h"

#include "UAFLoadAnimDatabasePoseAnimOp.generated.h"

#define UE_API UAFANIMGEN_API

namespace UE::AnimDatabase
{
	struct FPoseData;
}

namespace UE::UAF
{
	class FPoseValueBundle;
}

namespace UE::UAF
{
	/** Specifies an Anim Notify output produced from an Event attribute in the AutoEncoder */
	USTRUCT(BlueprintType)
	struct FUAFAnimDatabasePoseAnimNotifyOutput
	{
		GENERATED_BODY()

		/** Name of the Event attribute in the AutoEncoder */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName AttributeName = NAME_None;

		/** Class of the Anim Notify to output. Must be a UAF notify so that it is dispatched to a notify handler. */
		UPROPERTY(EditAnywhere, Category = "Entry")
		TSubclassOf<UUAFAnimNotify> AnimNotify;

		/** Amount of time before the event to output the notify */
		UPROPERTY(EditAnywhere, Category = "Entry", meta = (ClampMin = "-0.9", UIMin = "-0.9", ClampMax = "0.9", UIMax = "0.9", ForceUnits = "s"))
		float Apprehension = 0.0f;
	};

	/** Specifies an Anim Notify State output produced from a Bool or Float attribute in the AutoEncoder */
	USTRUCT(BlueprintType)
	struct FUAFAnimDatabasePoseAnimNotifyStateOutput
	{
		GENERATED_BODY()

		/** Name of the attribute in the AutoEncoder */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName AttributeName = NAME_None;

		/** Output whenever the provided attribute is active rather than when its value is set */
		UPROPERTY(EditAnywhere, Category = "Entry")
		bool bOutputAttributeActive = false;

		/** Class of the Anim Notify State to output. Must be a UAF notify state so that it is dispatched to a notify handler. */
		UPROPERTY(EditAnywhere, Category = "Entry")
		TSubclassOf<UUAFAnimNotifyState> AnimNotifyState;
	};

	/** Specifies a float curve output produced from an attribute in the AutoEncoder */
	USTRUCT(BlueprintType)
	struct FUAFAnimDatabasePoseCurveOutput
	{
		GENERATED_BODY()

		/** Name of the Bool, Float, or Angle attribute in the AutoEncoder */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName AttributeName = NAME_None;

		/** Output if the provided attribute is active rather than its value */
		UPROPERTY(EditAnywhere, Category = "Entry")
		bool bOutputAttributeActive = false;

		/** Output Curve name */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName OutputCurveName = NAME_None;
	};

	/** Specifies an animation attribute output produced from an attribute in the AutoEncoder */
	USTRUCT(BlueprintType)
	struct FUAFAnimDatabasePoseAttributeOutput
	{
		GENERATED_BODY()

		/** Name of the attribute in the AutoEncoder */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName AttributeName = NAME_None;

		/** Output if the provided attribute is active rather than its value */
		UPROPERTY(EditAnywhere, Category = "Entry")
		bool bOutputAttributeActive = false;

		/** Output Attribute name */
		UPROPERTY(EditAnywhere, Category = "Entry")
		FName OutputAttributeName = NAME_None;
	};

	/** Simple struct created to hold stable addresses to FAnimNotifyEvent which can outlive the AnimOp */
	struct FLoadAnimDatabasePoseAnimNotifyEntries : public UE::UAF::INotifyDispatchSource
	{
		// Notify event for each entry of AnimNotifyOutputs, followed by one for each entry of AnimNotifyStateOutputs.
		// These are allocated once and left at stable addresses since the notify dispatcher holds onto the references
		// it was given on previous frames to detect when notify states have ended.
		TArray<FAnimNotifyEvent> AnimNotifyEvents;
	};

	// Push a pose onto the stack from the provided AnimDatabase pose data, and output the curves, attributes, and notifies its attributes produce.
	USTRUCT()
	struct FUAFLoadAnimDatabasePoseAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFLoadAnimDatabasePoseAnimOp)

		UE_API FUAFLoadAnimDatabasePoseAnimOp();
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator) override;

		// Sets the source AnimDatabase pose data to load the pose from
		UE_API void SetPoseData(const TSharedPtr<UE::AnimDatabase::FPoseData>& InPoseData, const TArrayView<const FName> InBoneNames, const TArrayView<const int32> InBoneIndices);

		// Sets the AnimDatabase pose data from the previous frame, used to detect when events have been reached
		UE_API void SetPrevPoseData(const TSharedPtr<UE::AnimDatabase::FPoseData>& InPrevPoseData);

		// Sets the Delta Time used to produce the root motion delta
		UE_API void SetDeltaTime(float InDeltaTime);

		// Sets the tables which control what notifies are output from the attributes of the pose data
		UE_API void SetAnimNotifyOutputs(
			const TArrayView<const FUAFAnimDatabasePoseAnimNotifyOutput> InAnimNotifyOutputs,
			const TArrayView<const FUAFAnimDatabasePoseAnimNotifyStateOutput> InAnimNotifyStateOutputs);

		// Sets the table which controls what float curves are output from the attributes of the pose data
		UE_API void SetCurveOutputs(const TArrayView<const FUAFAnimDatabasePoseCurveOutput> InCurveOutputs);

		// Sets the table which controls what animation attributes are output from the attributes of the pose data
		UE_API void SetAttributeOutputs(const TArrayView<const FUAFAnimDatabasePoseAttributeOutput> InAttributeOutputs);

		// Sets the total blend weight + blending-out state captured during update
		UE_API void SetCapturedNotifyState(float InWeight, bool bInIsBlendingOut);

	private:

		// Resolves the pose data attribute index used by each output, warning about any entry which cannot be used
		void ResolveOutputAttributes();

		// Writes the float curves produced by CurveOutputs into the given value bundle
		void OutputCurves(FPoseValueBundle& ValueBundle) const;

		// Writes the animation attributes produced by AttributeOutputs into the given value bundle
		void OutputAttributes(FPoseValueBundle& ValueBundle) const;

		// List of Bone Names associated with every AnimDatabasePose bone index
		TArray<FName> BoneNames;

		// Bone indices from the AnimDatabasePose which are actually contained in the provided PoseData
		TArray<int32> BoneIndices;

		// AnimDatabase pose data to push onto the stack
		TSharedPtr<UE::AnimDatabase::FPoseData> PoseData;

		// AnimDatabase pose data from the previous frame. This is required to detect when events have been reached.
		TSharedPtr<UE::AnimDatabase::FPoseData> PrevPoseData;

		// DeltaTime for the pose data. This is required to produce root motion delta.
		float DeltaTime = 0.0f;

		// Table of Anim Notifies to output from the Event attributes of the pose data
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TArray<FUAFAnimDatabasePoseAnimNotifyOutput> AnimNotifyOutputs;

		// Table of Anim Notify States to output from the attributes of the pose data
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TArray<FUAFAnimDatabasePoseAnimNotifyStateOutput> AnimNotifyStateOutputs;

		// Struct containing the AnimNotifyEntries. This is via a Shared Ptr so that the address remains stable and the lifetime can outlive the op.
		TSharedPtr<FLoadAnimDatabasePoseAnimNotifyEntries> AnimNotifyEntries;

		// Pose data attribute index for each entry of AnimNotifyEvents, or INDEX_NONE when that entry cannot be used
		TArray<int32> AnimNotifyAttributeIndices;

		// Table of float curves to output from the attributes of the pose data
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TArray<FUAFAnimDatabasePoseCurveOutput> CurveOutputs;

		// Pose data attribute index for each entry of CurveOutputs, or INDEX_NONE when that entry cannot be used
		TArray<int32> CurveAttributeIndices;

		// Table of animation attributes to output from the attributes of the pose data
		UPROPERTY(VisibleAnywhere, Category = Properties)
		TArray<FUAFAnimDatabasePoseAttributeOutput> AttributeOutputs;

		// Pose data attribute index for each entry of AttributeOutputs, or INDEX_NONE when that entry cannot be used
		TArray<int32> OutputAttributeIndices;

		// If the attribute indices of every output table have been resolved for the current pose data
		bool bOutputAttributesResolved = false;

		// Total blend weight captured from the update context. For notify filtering.
		float CapturedNotifyWeight = 1.0f;

		// Blend out state captured from the update context. For notify filtering.
		bool bCapturedNotifyIsBlendingOut = false;
	};
}

#undef UE_API
