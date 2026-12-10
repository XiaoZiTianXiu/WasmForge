// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ControlRigTask.h"	// For FControlRigEventName
#include "Tools/ControlRigVariableMappings.h"
#include "UAF/AnimOpCore/UAFAnimOp.h"

#include "UAFControlRigAnimOp.generated.h"

#define UE_API UAFCONTROLRIG_API

class UUAFInputPoseValueBundleDataSource;

namespace UE::UAF
{
	class FPoseValueBundle;

	USTRUCT()
	struct FUAFControlRigSettings
	{
		GENERATED_BODY()

		/**
		 * If this is checked the rig's pose needs to be reset to its initial
		 * prior to evaluating the rig.
		 */
		UPROPERTY(EditAnywhere, AdvancedDisplay, Category = Settings)
		bool bResetInputPoseToInitial = true;

		/**
		 * If this is checked the bone pose coming from the Input will be
		 * transferred into the Control Rig.
		 */
		UPROPERTY(EditAnywhere, AdvancedDisplay, Category = Settings)
		bool bTransferInputPose = true;

		/**
		 * If this is checked the curves coming from the AnimBP will be
		 * transferred into the Control Rig.
		 */
		UPROPERTY(EditAnywhere, AdvancedDisplay, Category = Settings)
		bool bTransferInputCurves = true;

		/**
		* Is set, override the initial transforms with those taken from the mesh component
		*/
		UPROPERTY(EditAnywhere, Category = Settings, meta = (DisplayName = "Set Initial Transforms From Mesh"))
		bool bSetRefPoseFromSkeleton = false;

		/**
		 * Transferring the pose in global space guarantees a global pose match,
		 * while transferring in local space ensures a match of the local transforms.
		 * In general transforms only differ if the hierarchy topology differs
		 * between the Control Rig and the skeleton used in the AnimBP.
		 * Note: Turning this off can potentially improve performance.
		 */
		UPROPERTY(EditAnywhere, AdvancedDisplay, Category = Settings)
		bool bTransferPoseInGlobalSpace = false;

		// The customized event queue to run
		UPROPERTY(EditAnywhere, AdvancedDisplay, Category = Settings)
		TArray<FControlRigEventName> EventQueue;
	};

	/**
	 * FUAFControlRigAnimOp
	 *
	 */
	USTRUCT()
	struct FUAFControlRigAnimOp : public FUAFAnimOp
	{
		GENERATED_BODY()
		UAF_DECLARE_ANIMOP(FUAFControlRigAnimOp)

		UE_API FUAFControlRigAnimOp();

		/**
		 * Initializes the control rig.
		 *
		 * Pass false for bInitializeControlRig when the ControlRig instance belongs to the caller and
		 * has already been initialized. Initializing runs the rig's construction event and returns its
		 * controls to their defaults, discarding any values the owner has pushed in.
		 */
		UE_API void Initialize(
			FControlRigAssetStrongReference ControlRigReference,
			UControlRig* ControlRig,
			const FUAFControlRigSettings& Settings,
			const FControlRigVariableMappings::FCustomPropertyMappings* PropertyMappings = nullptr,
			bool bInitializeControlRig = true);

		// Resets the initial uninitialized state
		UE_API void Reset();

		// Marks the control rig as needing initialization on the next execute
		UE_API void RequestInit();

		// Called when the control rig has been initialized
		UE_API void OnControlRigInitialized();

		// Returns the ControlRig instance
		UControlRig* GetControlRig();

		// Returns the ControlRig variable mappings
		FControlRigVariableMappings& GetControlRigVariableMappings();

		// FUAFAnimOp impl
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator) override;

#if UE_ENABLE_DEBUG_DRAWING
		UE_API void SetComponentTransform(const FTransform& InComponentTransform);

		// The transform applied to the rig's debug draw instructions
		const FTransform& GetComponentTransform() const;
#endif

	private:
		bool CanExecute() const;
		void PoseToControlRig(const FPoseValueBundle& Pose);
		void ControlRigToPose(FPoseValueBundle& Pose);

#if UE_ENABLE_DEBUG_DRAWING
		void QueueControlRigDrawInstructions(FRigVMDrawInterface* InDebugDrawInterface) const;
#endif

		UPROPERTY(VisibleAnywhere, Category = Properties, DisplayName = "Control Rig")
		FControlRigAssetStrongReference ControlRigReference;

		UPROPERTY()
		TObjectPtr<UControlRig> ControlRig;

		UPROPERTY()
		TObjectPtr<UUAFInputPoseValueBundleDataSource> InputPoseDataSource;

		// Cached pointers to values owned by whoever owns this AnimOp
		const FUAFControlRigSettings* Settings = nullptr;

		FControlRigVariableMappings ControlRigVariableMappings;
		ControlRig::FAnimNextControlRigHierarchyMappings ControlRigHierarchyMappings;

		FControlRigIOSettings InputSettings;
		FControlRigIOSettings OutputSettings;

		uint16 LastBonesSerialNumberForCacheBones = 0;
		bool bControlRigRequiresInitialization = false;
		bool bUpdateInputOutputMapping = false;
		bool bClearEventQueueRequired = false;

		int32 LastLOD = INDEX_NONE;

#if UE_ENABLE_DEBUG_DRAWING
		FTransform ComponentTransform;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline UControlRig* FUAFControlRigAnimOp::GetControlRig()
	{
		return ControlRig;
	}

	inline FControlRigVariableMappings& FUAFControlRigAnimOp::GetControlRigVariableMappings()
	{
		return ControlRigVariableMappings;
	}

#if UE_ENABLE_DEBUG_DRAWING
	inline const FTransform& FUAFControlRigAnimOp::GetComponentTransform() const
	{
		return ComponentTransform;
	}
#endif
}

#undef UE_API
