// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Conditions/AnimNextStateTreeRigVMConditionBase.h"
#include "AnimNextExecuteContext.h"
#include "AnimNextRigVMAsset.h"
#include "Graph/AnimNextGraphContextData.h"
#include "Graph/AnimNextGraphInstance.h"
#include "StateTreeLinker.h"
#include "StateTreeExecutionContext.h"
#include "StructUtils/PropertyBag.h"
#include "TraitCore/ExecutionContext.h"
#include "UAFStateTreeContext.h"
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

#define LOCTEXT_NAMESPACE "AnimNextStateTreeRigVMConditionBase"


#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextStateTreeRigVMConditionBase)

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// FAnimNextStateTreeRigVMConditionBase

bool FAnimNextStateTreeRigVMConditionBase::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(TraitContextHandle);
	return true;
}

bool FAnimNextStateTreeRigVMConditionBase::TestCondition(FStateTreeExecutionContext& Context) const
{
	if (FAnimNextStateTreeRigVMConditionInstanceData* InstanceData = Context.GetInstanceDataPtr<FAnimNextStateTreeRigVMConditionInstanceData>(*this))
	{
		FUAFStateTreeContext& ExecContext = Context.GetExternalData(TraitContextHandle);
		FUAFAssetInstance* GraphInstance = ExecContext.GetVariablesOwner();
		if (!GraphInstance)
		{
			return false;
		}

		if (ResultIndex == INDEX_NONE)
		{
			return false;
		}

		FUAFRigVMComponent& RigVMComponent = GraphInstance->GetOrAddComponent<FUAFRigVMComponent>();

		// Lazily rebuild the cached Inputs/Outputs views when the bag's schema doesn't match the last build.
		if (InstanceData->Parameters.GetNumPropertiesInBag() != (InstanceData->Inputs.Num() + InstanceData->Outputs.Num()))
		{
			if (!UE::UAF::FFunctionArg::BuildFromBag(InstanceData->Parameters, InstanceData->Inputs, InstanceData->Outputs))
			{
				return false;
			}
		}

		if (InstanceData->Parameters.GetNumPropertiesInBag() != (InstanceData->Inputs.Num() + InstanceData->Outputs.Num()))
		{
			UE_LOGF(LogAnimation, Warning, "FAnimNextStateTreeRigVMConditionBase::TestCondition: parameter bag size (%d) does not match cached Inputs+Outputs (%d).", InstanceData->Parameters.GetNumPropertiesInBag(), InstanceData->Inputs.Num() + InstanceData->Outputs.Num());
			return false;
		}

		if (!RigVMComponent.CallFunction(UE::UAF::FFunctionCall::MultiArgumentFunctionCall(FunctionReference, InstanceData->Inputs, InstanceData->Outputs)))
		{
			return false;
		}

		// Pull the result out of the property bag
		return InstanceData->Parameters.GetValueBool(InstanceData->Parameters.GetPropertyBagStruct()->GetPropertyDescs()[ResultIndex]).GetValue();
	}

	return true;
}

#if WITH_EDITOR
FText FAnimNextStateTreeRigVMConditionBase::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	if (!FunctionReference.IsNone())
	{
		const FString FunctionName = FunctionReference.GetDisplayName();
		return FText::Format(LOCTEXT("UAF_StateTreeConditon_Desc", "Function ({0})"), FText::FromString(FunctionName));
	}
	return LOCTEXT("UAF_StateTreeConditon_FunctionMissingDesc", "Function (NONE)");
}

void FAnimNextStateTreeRigVMConditionBase::PostEditNodeChangeChainProperty(const FPropertyChangedChainEvent& PropertyChangedEvent, FStateTreeDataView InstanceDataView)
{
	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(FAnimNextStateTreeRigVMConditionBase, FunctionReference))
	{
		// Function Name selected has changed. Update param struct & result / event names used during execution.
		if (FAnimNextStateTreeRigVMConditionInstanceData* InstanceData = InstanceDataView.GetMutablePtr<FAnimNextStateTreeRigVMConditionInstanceData>())
		{
			UE::UAF::StateTree::FUtils::RegenerateParameterPropertyBag(FunctionReference, DefaultValues, InstanceData->Parameters, ResultIndex);
		}
	}
}

void FAnimNextStateTreeRigVMConditionBase::OnPreCompileAsset(FStateTreeDataView InstanceDataView)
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
bool FAnimNextStateTreeRigVMConditionBase::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FAnimNextStateTreeRigVMConditionBase::PostSerialize(const FArchive& Ar)
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (Ar.IsLoading())
	{
		if (RigVMFunctionHeader.IsValid() && !ConditionFunctionName.IsNone() && !InternalEventName.IsNone())
		{
			CallFunctionInfo.FunctionHeader = RigVMFunctionHeader;
			CallFunctionInfo.Function = ConditionFunctionName;
			CallFunctionInfo.FunctionEvent = InternalEventName;

			RigVMFunctionHeader = {};
			ConditionFunctionName = {};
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
					UE_LOGF(LogAnimation, Warning, "FAnimNextStateTreeRigVMConditionBase: failed to migrate legacy function '%ls' on %ls — condition will need to be rewired manually.", *CallFunctionInfo.Function.ToString(), *RigVMAsset->GetFName().ToString());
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
