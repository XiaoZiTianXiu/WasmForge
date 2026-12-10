// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tasks/AnimNextStateTreeRigVMTaskBase.h"
#include "AnimNextExecuteContext.h"
#include "Graph/AnimNextGraphContextData.h"
#include "Graph/AnimNextGraphInstance.h"
#include "StateTreeLinker.h"
#include "StateTreeExecutionContext.h"
#include "StructUtils/PropertyBag.h"
#include "TraitCore/ExecutionContext.h"
#include "UAFStateTreeContext.h"
#include "AnimNextRigVMAsset.h"
#include "Script/UAFRigVMComponent.h"
#include "Script/UAFScriptComponent.h"
#include "UObject/FortniteMainBranchObjectVersion.h"

#if WITH_EDITOR
#include "AnimNextStateTreeEditorOnlyTypes.h"
#include "RigVMBlueprintGeneratedClass.h"
#include "RigVMFunctions/RigVMFunctionDefines.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "UAFStateTreeRigVMUtils.h"
#include "UncookedOnlyUtils.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "AnimNextStateTreeRigVMTaskBase"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextStateTreeRigVMTaskBase)

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// FAnimNextStateTreeRigVMTaskBase

bool FAnimNextStateTreeRigVMTaskBase::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(TraitContextHandle);
	return true;
}

EStateTreeRunStatus FAnimNextStateTreeRigVMTaskBase::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (CallFunctionFrequency != EStateTreeFunctionCallFrequency::OnEnter)
	{
		return Super::EnterState(Context, Transition);
	}

	return CallFunction(Context);
}

void FAnimNextStateTreeRigVMTaskBase::StateCompleted(FStateTreeExecutionContext& Context, const EStateTreeRunStatus CompletionStatus, const FStateTreeActiveStates& CompletedActiveStates) const
{
	if (CallFunctionFrequency != EStateTreeFunctionCallFrequency::OnCompleted)
	{
		Super::StateCompleted(Context, CompletionStatus, CompletedActiveStates);
		return;
	}

	CallFunction(Context);
}

void FAnimNextStateTreeRigVMTaskBase::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	if (CallFunctionFrequency != EStateTreeFunctionCallFrequency::OnExit)
	{
		Super::ExitState(Context, Transition);
		return;
	}

	CallFunction(Context);
}

EStateTreeRunStatus FAnimNextStateTreeRigVMTaskBase::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	if (CallFunctionFrequency != EStateTreeFunctionCallFrequency::OnTick)
	{
		return Super::Tick(Context, DeltaTime);
	}

	return CallFunction(Context);
}

EStateTreeRunStatus FAnimNextStateTreeRigVMTaskBase::CallFunction(FStateTreeExecutionContext& Context) const
{
	if (FAnimNextStateTreeRigVMTaskInstanceData* InstanceData = Context.GetInstanceDataPtr<FAnimNextStateTreeRigVMTaskInstanceData>(*this))
	{
		FUAFStateTreeContext& ExecContext = Context.GetExternalData(TraitContextHandle);
		FUAFAssetInstance* GraphInstance = ExecContext.GetVariablesOwner();
		if (!GraphInstance)
		{
			return EStateTreeRunStatus::Failed;
		}

		FUAFRigVMComponent& RigVMComponent = GraphInstance->GetOrAddComponent<FUAFRigVMComponent>();

		// Lazily rebuild the cached Inputs/Outputs views when the bag's schema doesn't match the last build.
		if (InstanceData->Parameters.GetNumPropertiesInBag() != (InstanceData->Inputs.Num() + InstanceData->Outputs.Num()))
		{
			if (!UE::UAF::FFunctionArg::BuildFromBag(InstanceData->Parameters, InstanceData->Inputs, InstanceData->Outputs))
			{
				return EStateTreeRunStatus::Failed;
			}
		}

		if (InstanceData->Parameters.GetNumPropertiesInBag() != (InstanceData->Inputs.Num() + InstanceData->Outputs.Num()))
		{
			UE_LOGF(LogAnimation, Warning, "FAnimNextStateTreeRigVMTaskBase::CallFunction: parameter bag size (%d) does not match cached Inputs+Outputs (%d).", InstanceData->Parameters.GetNumPropertiesInBag(), InstanceData->Inputs.Num() + InstanceData->Outputs.Num());
			return EStateTreeRunStatus::Failed;
		}

		if (!RigVMComponent.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(FunctionReference, InstanceData->Inputs, InstanceData->Outputs)))
		{
			return EStateTreeRunStatus::Failed;
		}

		// @TODO: For now we use a fire & forget model. But in the future we might want users to be able to bind to the result value from a function
		// This will require a special UI customization, & standalone execute is useful for modifying existing vars. So save for later effort.
		//return InstanceData->Parameters.GetValueBool(InstanceData->Parameters.GetPropertyBagStruct()->GetPropertyDescs()[ResultIndex]).GetValue();

		return EStateTreeRunStatus::Running;
	}

	return EStateTreeRunStatus::Failed;
}

#if WITH_EDITOR
FText FAnimNextStateTreeRigVMTaskBase::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	if (!FunctionReference.IsNone())
	{
		const FString FunctionName = FunctionReference.GetDisplayName();
		return FText::Format(LOCTEXT("UAF_StateTreeTask_Desc", "Function ({0})"), FText::FromString(FunctionName));
	}
	return LOCTEXT("UAF_StateTreeTask_FunctionMissingDesc", "Function (NONE)");
}

void FAnimNextStateTreeRigVMTaskBase::PostEditNodeChangeChainProperty(const FPropertyChangedChainEvent& PropertyChangedEvent, FStateTreeDataView InstanceDataView)
{
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(FAnimNextStateTreeRigVMTaskBase, FunctionReference))
	{
		// Function selected has changed. Update param struct & result index.
		if (FAnimNextStateTreeRigVMTaskInstanceData* InstanceData = InstanceDataView.GetMutablePtr<FAnimNextStateTreeRigVMTaskInstanceData>())
		{
			UE::UAF::StateTree::FUtils::RegenerateParameterPropertyBag(FunctionReference, DefaultValues, InstanceData->Parameters, ResultIndex);
		}
	}
}

void FAnimNextStateTreeRigVMTaskBase::OnPreCompileAsset(FStateTreeDataView InstanceDataView)
{
	if (FInstanceDataType* InstanceData = InstanceDataView.GetMutablePtr<FInstanceDataType>())
	{
		if (UE::UAF::StateTree::FUtils::IsBindingOutDated(FunctionReference, DefaultValues, InstanceData->Parameters))
		{
			UE::UAF::StateTree::FUtils::RegenerateParameterPropertyBag(FunctionReference, DefaultValues, InstanceData->Parameters, ResultIndex);
		}
	}
}

#endif // WITH_EDITOR

#if WITH_EDITORONLY_DATA
bool FAnimNextStateTreeRigVMTaskBase::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FAnimNextStateTreeRigVMTaskBase::PostSerialize(const FArchive& Ar)
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (Ar.IsLoading())
	{
		if (RigVMFunctionHeader.IsValid() && !TaskFunctionName.IsNone() && !InternalEventName.IsNone())
		{
			CallFunctionInfo.FunctionHeader = RigVMFunctionHeader;
			CallFunctionInfo.Function = TaskFunctionName;
			CallFunctionInfo.FunctionEvent = InternalEventName;

			RigVMFunctionHeader = {};
			TaskFunctionName = {};
			InternalEventName = {};
		}
	}

	if (Ar.IsLoading() && Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::UAFFunctionRefactor)
	{
		if (CallFunctionInfo.FunctionHeader.IsValid())
		{
			const UObject* HostAsset = CallFunctionInfo.FunctionHeader.GetFunctionHostObject().GetObject();
			if (UUAFRigVMAsset* RigVMAsset = HostAsset ? HostAsset->GetTypedOuter<UUAFRigVMAsset>() : nullptr)
			{
				FAnimNextFunctionReference UpgradedFunctionReference = FAnimNextFunctionReference::FromHeader(CallFunctionInfo.FunctionHeader, RigVMAsset);

				if (UpgradedFunctionReference.IsNone() && !CallFunctionInfo.FunctionEvent.IsNone())
				{
					// Host asset's function header didn't resolve — try the deprecated event name as a last resort.
					UpgradedFunctionReference = FAnimNextFunctionReference::FromEventName(CallFunctionInfo.FunctionEvent, RigVMAsset);
				}

				// Retrieve header from asset-registry to handle renames
				const FRigVMGraphFunctionHeader CurrentHeader = UE::UAF::UncookedOnly::FUtils::ResolveFunctionHeader(UpgradedFunctionReference);
				if (CurrentHeader.IsValid())
				{
					FunctionReference = FAnimNextFunctionReference::FromHeader(CurrentHeader, UpgradedFunctionReference.GetObject());
				}
				else
				{
					// Either private function or not yet in AR during serialization - so keep upgraded reference instead
					FunctionReference = UpgradedFunctionReference;
				}

				if (FunctionReference.IsNone())
				{
					UE_LOGF(LogAnimation, Warning, "FAnimNextStateTreeRigVMTaskBase: failed to migrate legacy function '%ls' on %ls — task will need to be rewired manually.", *CallFunctionInfo.Function.ToString(), *RigVMAsset->GetFName().ToString());
				}
			}
		}
	}
	// Re-stamp a legacy variant-Guid reference onto the identity Guid
	if (Ar.IsLoading() && !FunctionReference.IsNone())
	{
		UE::UAF::UncookedOnly::FUtils::ReStampStaleFunctionReferenceGuid(FunctionReference);
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}
#endif // WITH_EDITORONLY_DATA

#undef LOCTEXT_NAMESPACE
