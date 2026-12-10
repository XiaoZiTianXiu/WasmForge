// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFControlRigAnimOp.h"

#include "AnimNode_ControlRigBase.h"
#include "ControlRigObjectBinding.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAFInputPoseValueBundleDataSource.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"

namespace UE::UAF
{
	namespace Private
	{
		bool bEnableControlRig = true;
		static FAutoConsoleVariableRef CVar_EnableControlRig(TEXT("UAF.ControlRig.Enable"), bEnableControlRig, TEXT("Whether or not to enable ControlRig execution"));

#if ENABLE_ANIM_DEBUG && UE_ENABLE_DEBUG_DRAWING
		bool bEnableControlRigDebug = false;
		static FAutoConsoleVariableRef CVar_EnableControlRigDebug(TEXT("UAF.ControlRig.Debug"), bEnableControlRigDebug, TEXT("Whether or not to enable ControlRig debug drawing"));
#endif
	}

	FUAFControlRigAnimOp::FUAFControlRigAnimOp()
		: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFControlRigAnimOp>();
	}

	void FUAFControlRigAnimOp::Initialize(
		FControlRigAssetStrongReference InControlRigReference,
		UControlRig* InControlRig,
		const FUAFControlRigSettings& InSettings,
		const FControlRigVariableMappings::FCustomPropertyMappings* PropertyMappings,
		bool bInitializeControlRig)
	{
		ControlRigReference = InControlRigReference;
		ControlRig = InControlRig;
		Settings = &InSettings;

		if (InControlRig)
		{
			// Provide available properties to the construction event
			if (PropertyMappings)
			{
				ControlRigVariableMappings.InitializeCustomProperties(InControlRig, *PropertyMappings);
				ControlRigVariableMappings.PropagateCustomInputProperties(InControlRig);
			}

			ControlRigHierarchyMappings.InitializeInstance();

			if (InControlRig->GetObjectBinding())
			{
				if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(FControlRigObjectBinding::GetBindableObject(InControlRig->GetObjectBinding()->GetBoundObject())))
				{
					InControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, SkeletalMeshComponent);
				}
			}

			UAnimationDataSourceRegistry* DataSourceRegistry = ControlRig->GetDataSourceRegistry();
			check(DataSourceRegistry);

			if (!InputPoseDataSource)
			{
				InputPoseDataSource = NewObject<UUAFInputPoseValueBundleDataSource>(GetTransientPackage());
			}

			DataSourceRegistry->RegisterDataSource(UUAFInputPoseValueBundleDataSource::GetKey(), InputPoseDataSource);

			// Skipped when the ControlRig belongs to whoever is driving this op. Initializing runs the
			// construction event and returns the controls to their defaults, which discards the values
			// an owner has already pushed in for this evaluation.
			if (bInitializeControlRig)
			{
				InControlRig->Initialize(true);
				InControlRig->RequestInit();
			}

			ControlRigHierarchyMappings.ResetRefPoseSetterHash();
			ControlRigVariableMappings.ResetCurvesInputToControlCache();

			if (PropertyMappings)
			{
				// Re-init Custom Properties after construction, as new controls could be created and might have to be remapped
				ControlRigVariableMappings.InitializeCustomProperties(InControlRig, *PropertyMappings);
				ControlRigVariableMappings.PropagateCustomInputProperties(InControlRig);
			}
		}
	}

	void FUAFControlRigAnimOp::Reset()
	{
		ControlRig = nullptr;
		Settings = nullptr;
		InputPoseDataSource = nullptr;
	}

	void FUAFControlRigAnimOp::RequestInit()
	{
		if (ControlRig)
		{
			ControlRig->RequestInit();
		}

		bControlRigRequiresInitialization = true;
		LastBonesSerialNumberForCacheBones = 0;
		ControlRigHierarchyMappings.InitializeInstance();
		ControlRigHierarchyMappings.ResetRefPoseSetterHash();
		bUpdateInputOutputMapping = true;
	}

	void FUAFControlRigAnimOp::OnControlRigInitialized()
	{
		ControlRigHierarchyMappings.ResetRefPoseSetterHash();
	}

	void FUAFControlRigAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_ControlRig, FColor::Red);

		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ControlRig", ControlRig.Get());
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ControlRigReference", FStructView::Make(ControlRigReference));

		if (!ControlRig)
		{
			return;
		}

		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
		FPoseValueBundle& Input = InputRef->GetMutable();

		if (Input.IsEmpty())
		{
			Input.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local));
		}

		// Before we start modifying the RigHierarchy, we need to lock the rig to avoid corrupted state
		UE::TScopeLock LockRig(ControlRig->GetEvaluateMutex());

		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (Hierarchy == nullptr)
		{
			return;
		}

		// Pipe in the value bundle to the RigVM so units can consume labels
		if (InputPoseDataSource)
		{
			InputPoseDataSource->SetPoseValueBundle(&Input);
			InputPoseDataSource->SetActiveNamedSet(Evaluator.GetActiveNamedSet());
			InputPoseDataSource->SetLabelBinding(Evaluator.GetActiveEvaluationContext().GetLabelBinding());
		}

		// Convert from value bundle to legacy format
		UE::Anim::FMeshAttributeContainer MeshAttributeContainer;
		ConvertAttributes(Input, MeshAttributeContainer);

		// temporarily give control rig access to the stack allocated attribute container
		// control rig may have rig units that can add/get attributes to/from this container
		UControlRig::FAnimAttributeContainerPtrScope AttributeScope(ControlRig, MeshAttributeContainer);

		const int32 CurrentLOD = Evaluator.GetCurrentLOD();
		const bool bIsLODChange = LastLOD != CurrentLOD;
		LastLOD = CurrentLOD;

		const bool bRunPrepareForExecution = bIsLODChange || bControlRigRequiresInitialization || bUpdateInputOutputMapping;
		if (bRunPrepareForExecution)
		{
			if (ControlRig->IsConstructionModeEnabled() || (ControlRig->IsConstructionRequired() && bRunPrepareForExecution))
			{
				ControlRig->Execute(FRigUnit_PrepareForExecution::EventName);
				ControlRig->Execute(FRigUnit_PostPrepareForExecution::EventName);
			}

			// UpdateInputOutputMappingIfRequired was done in CacheBones, but there is no AnimNext equivalent
			ControlRigHierarchyMappings.UpdateInputOutputMappingIfRequired(ControlRig
				, ControlRig->GetHierarchy()
				, Input
				, CurrentLOD
				, TArray<FBoneReference>()
				, TArray<FBoneReference>()
				, nullptr
				, Settings->bTransferPoseInGlobalSpace
				, Settings->bResetInputPoseToInitial);

			bUpdateInputOutputMapping = false;
			bControlRigRequiresInitialization = false;
		}

		if (!ControlRigHierarchyMappings.IsUpdateToDate(Hierarchy))
		{
			ControlRigHierarchyMappings.PerformUpdateToDate(ControlRig
				, Hierarchy
				, Input
				, CurrentLOD
				, nullptr
				, Settings->bTransferPoseInGlobalSpace
				, Settings->bResetInputPoseToInitial);
		}

		// first update input to the system
		PoseToControlRig(Input);

		const TGuardValue<bool> ResetCurrentTransfromsAfterConstructionGuard = ControlRig->GetResetCurrentTransformsAfterConstructionGuard(true);

#if WITH_EDITOR
		if (Hierarchy->IsTracingChanges())
		{
			Hierarchy->StorePoseForTrace(TEXT("FUAFControlRigAnimOp::BeforeEvaluate"));
		}
#endif

		// pick the event to run
		if (Settings->EventQueue.IsEmpty())
		{
			if (bClearEventQueueRequired)
			{
				ControlRig->SetEventQueue({ FRigUnit_BeginExecution::EventName });
				bClearEventQueueRequired = false;
			}
		}
		else
		{
			TArray<FName> EventNames;
			Algo::Transform(Settings->EventQueue, EventNames, [](const FControlRigEventName& InEventName)
				{
					return InEventName.EventName;
				});
			ControlRig->SetEventQueue(EventNames);
			bClearEventQueueRequired = true;
		}

		if (ControlRig->IsAdditive())
		{
			ControlRig->ClearPoseBeforeBackwardsSolve();
		}

		// evaluate control rig
		// UpdateGetAssetUserDataDelegate(Params.ControlRig); // Removed in AnimNext, do we need an equivalent ?
		ControlRig->Evaluate_AnyThread();

		if (InputPoseDataSource)
		{
			InputPoseDataSource->ClearEvaluationState();
		}

		// Construction can run inside Evaluate_AnyThread, after the IsUpdateToDate check above
		// already passed. Recompiling the rig is one way in: UControlRig::Initialize calls
		// RequestConstruction, and the construction event calls URigHierarchy::ResetToDefault,
		// which unlinks the pose adapter and drops its cached storage indices. Re-commit the
		// mapping before reading the pose back out, the same way
		// FAnimNode_ControlRigBase::ExecuteControlRig does.
		if (!ControlRigHierarchyMappings.IsUpdateToDate(Hierarchy))
		{
			ControlRigHierarchyMappings.PerformUpdateToDate(ControlRig
				, Hierarchy
				, Input
				, CurrentLOD
				, nullptr
				, Settings->bTransferPoseInGlobalSpace
				, Settings->bResetInputPoseToInitial);

			ControlRigHierarchyMappings.UpdateDirtyStatesAfterEvaluate(Hierarchy);
		}

#if ENABLE_ANIM_DEBUG && UE_ENABLE_DEBUG_DRAWING
		// When Control Rig is at editing time (in CR editor), draw instructions are consumed by ControlRigEditMode, so we need to skip drawing here.
		const bool bShowDebug =
			// We support both the old AnimBP debug draw CVar and a new UAF one
			(CVarAnimNodeControlRigDebug.GetValueOnAnyThread() == 1 || Private::bEnableControlRigDebug) &&
			ControlRig->ExecutionType != ERigExecutionType::Editing;

		if (bShowDebug)
		{
			if (FRigVMDrawInterface* DebugDrawInterface = Evaluator.GetDebugDrawInterface())
			{
				QueueControlRigDrawInstructions(DebugDrawInterface);
			}
		}
#endif

#if WITH_EDITOR
		if (Hierarchy->IsTracingChanges())
		{
			Hierarchy->StorePoseForTrace(TEXT("FUAFControlRigAnimOp::AfterEvaluate"));
		}
#endif

		// now update output
		ControlRigToPose(Input);

		// Convert from legacy format to value bundle
		ConvertAttributes(MeshAttributeContainer, Input);
	}

	bool FUAFControlRigAnimOp::CanExecute() const
	{
		if (!Private::bEnableControlRig)
		{
			return false;
		}

		if (!ControlRigHierarchyMappings.CanExecute())
		{
			return false;
		}

		if (ControlRig)
		{
			return ControlRig->CanExecute();
		}

		return false;
	}

	void FUAFControlRigAnimOp::PoseToControlRig(const FPoseValueBundle& Pose)
	{
		if (!CanExecute())
		{
			return;
		}

		ControlRigHierarchyMappings.UpdateInput(ControlRig
			, Pose
			, InputSettings
			, OutputSettings
			, nullptr
			, Settings->bTransferInputPose
			, Settings->bResetInputPoseToInitial
			, Settings->bTransferPoseInGlobalSpace
			, Settings->bTransferInputCurves);

		// Convert from value bundle to legacy format
		FBlendedCurve Curves;
		ConvertCurves(Pose, Curves);
	}

	void FUAFControlRigAnimOp::ControlRigToPose(FPoseValueBundle& Pose)
	{
		if (!CanExecute())
		{
			return;
		}

		ControlRigHierarchyMappings.UpdateOutput(ControlRig
			, Pose
			, OutputSettings
			, nullptr
			, Settings->bTransferPoseInGlobalSpace);

		// Convert from value bundle to legacy format
		FBlendedCurve Curves;
		ConvertCurves(Pose, Curves);

		// Convert from legacy format to value bundle
		ConvertCurves(Curves, Pose);
	}

#if UE_ENABLE_DEBUG_DRAWING
	void FUAFControlRigAnimOp::QueueControlRigDrawInstructions(FRigVMDrawInterface* InDebugDrawInterface) const
	{
		for (FRigVMDrawInstruction& Instruction : ControlRig->GetDrawInterface().Instructions)
		{
			if (!Instruction.IsValid())
			{
				continue;
			}

			const FTransform InstructionTransform = Instruction.Transform * ComponentTransform;
			Instruction.Transform = InstructionTransform;
			InDebugDrawInterface->DrawInstruction(Instruction);
		}
	}

	void FUAFControlRigAnimOp::SetComponentTransform(const FTransform& InComponentTransform)
	{
		ComponentTransform = InComponentTransform;
	}
#endif
}
