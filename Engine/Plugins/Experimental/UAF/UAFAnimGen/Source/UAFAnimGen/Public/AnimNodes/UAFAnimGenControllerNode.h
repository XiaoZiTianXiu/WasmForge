// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "AnimOps/UAFLoadAnimDatabasePoseAnimOp.h"

#include "AnimGenController.h"

namespace UE::Learning
{
	struct FNeuralNetworkInference;
}

#include "UAFAnimGenControllerNode.generated.h"

#define UE_API UAFANIMGEN_API

namespace UE::UAF
{
	// Anim node shared data for an AnimGenController
	USTRUCT(DisplayName = "AnimGen Controller")
	struct FUAFAnimGenControllerNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		/** Controller asset used by the node */
		UPROPERTY(EditAnywhere, Category = "Properties", meta = (ShowOnNode))
		TObjectPtr<UAnimGenController> Controller;

		/** Control Object taken as input */
		UPROPERTY(EditAnywhere, Category = "Properties", meta = (BindableStructType = "/Script/AnimGen.AnimGenControlObject", ShowOnNode))
		FBindableStruct ControlObject;

		/** Control Object Element from Control Object to use as input */
		UPROPERTY(EditAnywhere, Category = "Properties", meta = (BindableStructType = "/Script/AnimGen.AnimGenControlObjectElement"))
		FBindableStruct ControlObjectElement;

		/** Which LOD level to use */
		UPROPERTY(EditAnywhere, Category = "Properties", meta = (ClampMin = "0", UIMin = "0", ClampMax = "2", UIMax = "2"))
		FBindableInt32 LODLevel = 0;

		/** Random Seed to initialize sampling with */
		UPROPERTY(EditAnywhere, Category = "Properties", meta = (ClampMin = "0", UIMin = "0"))
		int32 Seed = 1234;

		/** If to reset the node when it becomes relevant */
		UPROPERTY(EditAnywhere, Category = "Properties")
		bool bResetOnBecomingRelevant = true;


		/** The period at which to evaluate the controller in frames. Increasing this can improve performance at the cost of some responsiveness. */
		UPROPERTY(EditAnywhere, Category = "Evaluation", meta = (ClampMin = "0.0", UIMin = "0.0", ClampMax = "8.0", UIMax = "8.0"))
		FBindableFloat EvaluationPeriodInFrames = 0.0f;

		/** If to force an evaluation of the controller this frame */
		UPROPERTY(EditAnywhere, Category = "Evaluation", meta = (DisplayName = "Force Evaluation"))
		FBindableBool bForceEvaluation = false;


		/** Minimum Smoothing time to use - mixes the predicted pose with an integration of the predicted velocity. */
		UPROPERTY(EditAnywhere, Category = "Smoothing", meta = (ClampMin = "0.0", UIMin = "0.0"))
		float MinPoseSmoothingTime = 0.1f;

		/** Maximum Smoothing time to use - mixes the predicted pose with an integration of the predicted velocity. */
		UPROPERTY(EditAnywhere, Category = "Smoothing", meta = (ClampMin = "0.0", UIMin = "0.0"))
		float MaxPoseSmoothingTime = 0.25f;

		/** Smoothing to apply to predicted velocities. */
		UPROPERTY(EditAnywhere, Category = "Smoothing", meta = (ClampMin = "0.0", UIMin = "0.0"))
		float VelocitySmoothingTime = 0.05f;

		/** Smoothing to apply to predicted attributes */
		UPROPERTY(EditAnywhere, Category = "Smoothing", meta = (ClampMin = "0.0", UIMin = "0.0"))
		float AttributeSmoothingTime = 0.0f;


		/** Array of curve outputs, produced from the attributes of the Auto-Encoder */
		UPROPERTY(EditAnywhere, Category = "Additional Outputs")
		TArray<FUAFAnimDatabasePoseCurveOutput> CurveOutputs;

		/** Array of animation attribute outputs, produced from the attributes of the Auto-Encoder */
		UPROPERTY(EditAnywhere, Category = "Additional Outputs")
		TArray<FUAFAnimDatabasePoseAttributeOutput> AttributeOutputs;

		/** Array of Anim Notify outputs, produced from the Event attributes of the Auto-Encoder */
		UPROPERTY(EditAnywhere, Category = "Additional Outputs")
		TArray<FUAFAnimDatabasePoseAnimNotifyOutput> AnimNotifyOutputs;

		/** Array of Anim Notify State outputs, produced from the attributes of the Auto-Encoder */
		UPROPERTY(EditAnywhere, Category = "Additional Outputs")
		TArray<FUAFAnimDatabasePoseAnimNotifyStateOutput> AnimNotifyStateOutputs;


		/** If to clamp to zero root velocities that are below a given threshold */
		UPROPERTY(EditAnywhere, Category = "Root Velocity Deadzone")
		bool bApplyRootVelocityDeadzone = true;

		/** Minimum linear velocity under which it will be clamped to zero when clamping is enabled */
		UPROPERTY(EditAnywhere, Category = "Root Velocity Deadzone", meta = (EditCondition = "bApplyRootVelocityDeadzone", HideEditConditionToggle, ClampMin = "0.0", UIMin = "0.0", ForceUnits = "cm/s"))
		float RootLinearVelocityDeadzone = 1.0f;

		/** Minimum angular velocity under which it will be clamped to zero when clamping is enabled */
		UPROPERTY(EditAnywhere, Category = "Root Velocity Deadzone", meta = (EditCondition = "bApplyRootVelocityDeadzone", HideEditConditionToggle, ClampMin = "0.0", UIMin = "0.0", ForceUnits = "deg/s"))
		float RootAngularVelocityDeadzone = 0.1f;

		// FUAFAnimNodeData impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};
	
	// Runtime instance of the AnimGenController node
	struct FUAFAnimGenControllerNode : public FUAFAnimNode
	{
	public:
		typedef FUAFAnimGenControllerNodeDesc DescType;

		UE_API explicit FUAFAnimGenControllerNode(FUAFAnimGraphUpdateContext& Context, const FUAFAnimGenControllerNodeDesc& InDesc);

		// Called by MakeAnimNode. Puts an implicit notify injection site around the node when a notify state output
		// is a spawn modifier state with no SiteTag.
		UE_API static void PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		
		// Anim Op to load a pose from UE::AnimDatabase::FPoseData produced by network
		FUAFLoadAnimDatabasePoseAnimOp LoadPoseOp;

		// Reference to Node Description
		const FUAFAnimGenControllerNodeDesc& Desc;

		// If the controller provided in Desc is valid
		bool bControllerValid = false;

		/** Random state used for sampling initial noise */
		uint32 RandomState = 1234;

		// Control Variables

		bool bControlsValid = false;
		int32 ControlVectorSize = 0;
		int32 EncodedControlVectorSize = 0;
		int32 ControlDistributionVectorSize = 0;
		TLearningArray<2, float> ControlVector;
		TLearningArray<2, float> EncodedControlVector;

		// Pose Variables

		float BlockTime = 0.0f;
		bool bPoseStateRequiresReset = true;
		int32 EncodedPoseVectorSize = 0;
		int32 PoseVectorSize = 0;
		TLearningArray<2, float> EncodedPoseVector;
		TLearningArray<2, float> EncodedPoseVectorBlock;
		TLearningArray<2, float> UnnormalizedEncodedPoseVector;
		TLearningArray<2, float> PoseVector;
		TSharedPtr<UE::AnimDatabase::FPoseData> CurrPoseData;
		TSharedPtr<UE::AnimDatabase::FPoseData> PrevPoseData;
		UE::AnimDatabase::FPoseData OutputPoseData;

		// Network Instances

		TLearningArray<2, float> DenoiserInputVector;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> ControlEncoderInference;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> LOD0Inference;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> LOD1Inference;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> LOD2Inference;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> EncoderInference;
		TSharedPtr<UE::Learning::FNeuralNetworkInference> DecoderInference;
	};
	
} // namespace UE::UAF

#undef UE_API