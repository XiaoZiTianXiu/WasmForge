// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFStateTreeNode.h"

#include "AnimNextStateTreeSchema.h"
#include "StateTreeExecutionContext.h"
#include "UAFStateTreeNodeContext.h"
#include "Script/UAFRigVMComponent.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Logging/StructuredLog.h"
#include "Misc/ScopeExit.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFSimpleTransitionNode.h"
#include "UAF/AnimNodeCore/UAFGraphFactoryAssetAnimNodeFactory.h"
#include "ObjectTrace.h"

#if ENABLE_ANIM_DEBUG 
#include "Debugger/StateTreeRuntimeValidation.h"
#endif // ENABLE_ANIM_DEBUG

namespace UE::UAF::StateTree
{
	
FUAFStateTreeNode::FUAFStateTreeNode(FUAFAnimGraphUpdateContext& Context, const UAnimNextStateTree* InAsset, const FUAFAssetParameterBindings* InParameterBindings)
	: FUAFBlendStackNode(Context)
	, Asset(InAsset)
	, AssetInstance(InAsset, Context.GetVariablesOwner())
{
	InitializeAs<FUAFStateTreeNode>(Context);

	// Parameters resolve against the enclosing variables owner, and are in place before the state tree starts.
	if (InParameterBindings != nullptr)
	{
		ParameterBindingsInstance.Initialize(*InParameterBindings, AssetInstance, Context.GetVariablesOwner());
	}

	// A state can reference this state tree, and building it inside itself would recurse without end. Without a state
	// tree to run, this node outputs a null pose.
	StateTree = Asset && Context.CanUseAsset(Asset) ? Asset->StateTree : nullptr;

	if (StateTree)
	{
		// Initialize inside our variable scope
		Context.PushVariablesOwner(&AssetInstance);
		ON_SCOPE_EXIT
		{
			Context.PopVariablesOwner();
		};

		UObject* Owner = GetTransientPackage();
#if ENABLE_ANIM_DEBUG 
		Owner = const_cast<UObject*>(Context.GetHostObject());
		// @TODO: Makes unique, but breaks visual logger
		Owner = Owner ? Owner->GetOuter() : Owner;

		if (!Owner)
		{
			return;
		}
#endif // ENABLE_ANIM_DEBUG

		FStateTreeExecutionContext StateTreeExecutionContext(*Owner, *StateTree, InstanceData);
	
		FUAFStateTreeNodeContext UAFStateTreeContext(Context, this);
		StateTreeExecutionContext.SetContextDataByName(UStateTreeAnimNextSchema::AnimStateTreeExecutionContextName, FStateTreeDataView(FUAFStateTreeContext::StaticStruct(), &UAFStateTreeContext));

#if UAF_TRACE_ENABLED
		UAF_TRACE_ANIMNODE(Context, this);
		StateTreeExecutionContext.SetOuterTraceId(GetDebugInstanceId());
#endif

		const FInstancedPropertyBag& StateTreeParameters = StateTree->GetDefaultParameters();
		StateTreeExternalParameters.Reset();

		StateTreeExecutionContext.SetCollectExternalDataCallback(FOnCollectStateTreeExternalData::CreateLambda([this, &UAFStateTreeContext](const FStateTreeExecutionContext& Context, const UStateTree* InStateTree, TArrayView<const FStateTreeExternalDataDesc> ExternalDataDescs, TArrayView<FStateTreeDataView> OutDataViews) -> bool
			{
				for (int32 Index = 0; Index < ExternalDataDescs.Num(); Index++)
				{
					const FStateTreeExternalDataDesc& ItemDesc = ExternalDataDescs[Index];
					if (ItemDesc.Struct != nullptr)
					{
						if (ItemDesc.Struct->IsChildOf(FUAFStateTreeContext::StaticStruct()))
						{
							OutDataViews[Index] = FStateTreeDataView(FUAFStateTreeContext::StaticStruct(), reinterpret_cast<uint8*>(&UAFStateTreeContext));
						}
					}
				}

				return true;
			}));

		if (StateTreeExecutionContext.IsValid())
		{
			StateTreeExecutionContext.Start(); // todo: call Stop in destructor?
		}
	}
}

void FUAFStateTreeNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(Controller_Update_StateTree, FColor::Blue);

	// Bound parameters track their sources every update, and constants were applied once on creation.
	// Sources resolve against the enclosing variables owner, so this runs before this node pushes its own asset instance.
	ParameterBindingsInstance.Update(AssetInstance, Context.GetVariablesOwner());

	Context.PushVariablesOwner(&AssetInstance);

	FUAFBlendStackNode::PreUpdate(Context);

	// Trace the asset on the node, and an AssetInfo line to show up in the AssetInfo tracks
	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(StateTree)));
	UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), StateTree, Context.GetTotalWeight(), "Asset");

	if (StateTree)
	{
		UObject* Owner = GetTransientPackage();
#if ENABLE_ANIM_DEBUG 
		Owner = const_cast<UObject*>(Context.GetHostObject());
		// @TODO: Makes unique, but breaks visual logger
		Owner = Owner ? Owner->GetOuter() : Owner;

		if (!Owner)
		{
			Owner = GetTransientPackage();
		}
#endif // ENABLE_ANIM_DEBUG 
	
		FStateTreeExecutionContext StateTreeExecutionContext(*Owner, *StateTree, InstanceData);
	
		if (StateTreeExecutionContext.GetLastTickStatus() != EStateTreeRunStatus::Failed)
		{
			FUAFStateTreeNodeContext UAFStateTreeContext(Context, this);
			StateTreeExecutionContext.SetContextDataByName(UStateTreeAnimNextSchema::AnimStateTreeExecutionContextName, FStateTreeDataView(FUAFStateTreeContext::StaticStruct(), reinterpret_cast<uint8*>(&UAFStateTreeContext)));
			StateTreeExecutionContext.SetExternalGlobalParameters(&StateTreeExternalParameters);
#if OBJECT_TRACE_ENABLED
			StateTreeExecutionContext.SetOuterTraceId(FObjectTrace::GetObjectId(Owner)); // todo setting outer id to outer object for now
#endif
			StateTreeExecutionContext.SetCollectExternalDataCallback(FOnCollectStateTreeExternalData::CreateLambda([this, &UAFStateTreeContext]( const FStateTreeExecutionContext& Context, const UStateTree* InStateTree, TArrayView<const FStateTreeExternalDataDesc> ExternalDataDescs, TArrayView<FStateTreeDataView> OutDataViews) -> bool
			{
				for (int32 Index = 0; Index < ExternalDataDescs.Num(); Index++)
				{
					const FStateTreeExternalDataDesc& ItemDesc = ExternalDataDescs[Index];
					if (ItemDesc.Struct != nullptr)
					{
					   if (ItemDesc.Struct->IsChildOf(FUAFStateTreeContext::StaticStruct()))
					   {
						   OutDataViews[Index] = FStateTreeDataView(FUAFStateTreeContext::StaticStruct(), reinterpret_cast<uint8*>(&UAFStateTreeContext));
					   }
				   }
			   }
		
			   return true;
		   }));

			StateTreeExecutionContext.Tick(Context.GetDeltaTime());
		}
	}

	ValidateSingleChild();
}

void FUAFStateTreeNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	FUAFBlendStackNode::PostUpdate(Context);

	Context.PopVariablesOwner();
}

void FUAFStateTreeNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
{
	FUAFStateTreeNode* That = static_cast<FUAFStateTreeNode*>(This);
	Collector.AddReferencedObject(That->Asset);
	Collector.AddReferencedObject(That->StateTree);
	Collector.AddPropertyReferencesWithStructARO(FUAFAssetInstance::StaticStruct(), &That->AssetInstance);
}
	
void FUAFStateTreeNode::BlendTo(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodeDesc* NodeDesc, const FUAFTransitionDesc* TransitionBlend)
{
	FUAFAnimNodePtr TargetInstance = NodeDesc->CreateInstance(Context);
	TransitionTo(Context, TargetInstance,  TransitionBlend);
}
	
void FUAFStateTreeNode::BlendTo(FUAFAnimGraphUpdateContext& Context, TConstStructView<FUAFGraphFactoryAsset> AssetData, FUAFTransitionDesc* TransitionBlend)
{
	FUAFAnimNodePtr TargetInstance = FUAFGraphFactoryAssetAnimNodeFactory::CreateUAFAnimNodeFromObject(AssetData, Context);
	TransitionTo(Context, TargetInstance,  TransitionBlend);
}

#if UAF_TRACE_ENABLED
FString FUAFStateTreeNode::GetDebugName() const
{
	if (StateTree)
	{
		return StateTree->GetName();
	}
	else
	{
		return "State Tree";
	}
}

UStruct* FUAFStateTreeNode::GetDebugStruct() const
{
	return FUAFStateTreeNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr  FUAFStateTreeNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	if (StateTree && StateTree->StateTree)
	{
		return MakeAnimNode<FUAFStateTreeNode>(Context, StateTree, &Parameters);
	}

	// The node has no state tree, and thus it can play nothing.
	UE_LOGFMT(LogAnimation, Error,
		"FUAFStateTreeNodeDesc: no state tree asset is set, so the node gives an empty pose. Host: '{Host}'",
		("Host", GetNameSafe(Context.GetHostObject())));

	return MakeAnimNode<FUAFNullPoseNode>(Context);
}

void* FUAFStateTreeNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
{
	if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
	{
		return static_cast<IUAFAnimNodeDescHasAsset*>(this);
	}

	if (Id == IAnimNodeDescHasParameterBindings::InterfaceId)
	{
		return static_cast<IAnimNodeDescHasParameterBindings*>(this);
	}

	return nullptr;
}

#if WITH_EDITOR
bool FUAFStateTreeNodeDesc::RefreshParameterBindings(TArray<FName>* OutDroppedBindings)
{
	return Parameters.Refresh(StateTree, OutDroppedBindings);
}
#endif

}