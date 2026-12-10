// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFUseExternalPoseNode.h"

#include "Engine/SkeletalMesh.h"
#include "Graph/AnimNext_LODPose.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModuleInstance.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFUseExternalPoseNode)

namespace UE::UAF
{

// ---------------------------------------------------------------------------
// FUAFUseExternalPoseNodeDesc
// ---------------------------------------------------------------------------

FUAFAnimNodePtr FUAFUseExternalPoseNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFUseExternalPoseNode>(Context, *this);
}

// ---------------------------------------------------------------------------
// FUAFUseExternalPoseNode
// ---------------------------------------------------------------------------

FUAFUseExternalPoseNode::FUAFUseExternalPoseNode(FUAFAnimGraphUpdateContext& Context, const FUAFUseExternalPoseNodeDesc& InData)
	: FUAFAnimNode(Context)
{
	InitializeAs<FUAFUseExternalPoseNode>(Context);

	NodeDesc = &InData;

	ExternalPoseOp.SetDebugOwner(this);
	RemapPoseOp.SetDebugOwner(this);
	RemapPoseOp.InputOp = &ExternalPoseOp;

	// A single method authored on the node, an unset method means plain remapping
	TUniquePtr<FUAFRetargetAnimOp> InitialRetargetOp;
	if (const FUAFRetargetMethodDesc* MethodDesc = InData.RetargetMethod.GetPtr())
	{
		InitialRetargetOp = MethodDesc->CreateOp();
	}

	// A null op selects the plain remapping path
	ApplyRetargetMethodOp(MoveTemp(InitialRetargetOp));
}

void FUAFUseExternalPoseNode::ApplyRetargetMethodOp(TUniquePtr<FUAFRetargetAnimOp>&& Op)
{
	RetargetMethodOp = MoveTemp(Op);
	ExternalPoseOp.bPreserveSourcePose = RetargetMethodOp.IsValid();
	PostAnimOps.Reset();

	if (RetargetMethodOp.IsValid())
	{
		PostAnimOps.Add(&ExternalPoseOp);
		RetargetMethodOp->SetDebugOwner(this);
		PostAnimOps.Add(RetargetMethodOp.Get());
		PostAnimOps.Add(&RemapPoseOp);
		PostAnimOpsView = FUAFAnimOpArrayView::Make(PostAnimOps);
		SetPostAnimOp(&PostAnimOpsView);
	}
	else
	{
		SetPostAnimOp(&ExternalPoseOp);
	}
}

void FUAFUseExternalPoseNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(static_cast<FUAFUseExternalPoseNode*>(This)->SourceSchema);
}

void FUAFUseExternalPoseNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Clear borrowed pointers before releasing the previous frame's provider.
	ExternalPoseOp.CachedPoseSnapshot = nullptr;
	ExternalPoseOp.CachedLODPose = nullptr;
	ExternalPoseOp.TargetRefPose = nullptr;
	ExternalPoseOp.SourceNamedSet = nullptr;
	SourceSchema = nullptr;

	const FUAFRetargetMethodDesc* RetargetDesc = NodeDesc->RetargetMethod.GetPtr();
	if (RetargetMethodOp.IsValid())
	{
		RetargetMethodOp->SetInputPose(nullptr, nullptr);
	}
	CachedInputBundle.SetAsRefPose();

	FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
	if (!VariablesOwner)
	{
		return;
	}

	if (RetargetDesc != nullptr)
	{
		// Retry creation when variable bindings become available.
		if (!RetargetMethodOp.IsValid())
		{
			ApplyRetargetMethodOp(RetargetDesc->CreateOp());
		}

		// Resolve the method's variable bindings, variable access is update-phase only
		if (RetargetMethodOp.IsValid())
		{
			RetargetDesc->EvaluateVariableBindings(Context, RetargetMethodOp.Get());
		}
	}

	if (NodeDesc->InputPose.IsNone())
	{
		return;
	}

	// Cache the target reference pose from the module's output component.
	// Used during EvaluateValues to remap bones if the source and target skeletons differ.
	if (FAnimNextModuleInstance* ModuleInstance = VariablesOwner->GetRootInstance())
	{
		if (const FUAFSystemOutputComponent* OutputComponent = ModuleInstance->TryGetComponent<FUAFSystemOutputComponent>())
		{
			const FAnimNextGraphReferencePose& GraphRefPose = OutputComponent->GetRefPose();
			if (GraphRefPose.ReferencePose.IsValid())
			{
				ExternalPoseOp.TargetRefPose = &GraphRefPose.ReferencePose.GetRef<TReferencePose<FDefaultAllocator, FDefaultSetAllocator>>();
			}
		}
	}

	// Cache the input pose here, variable access is update-phase only.
	if (VariablesOwner->GetVariable<FUAFValueBundle>(NodeDesc->InputPose, CachedInputBundle) == EPropertyBagResult::Success)
	{
		if (const IVirtualValueBundle* Impl = CachedInputBundle.GetImpl())
		{
			// Concrete values are validated against the active schema during evaluation.
			// Providers without a value bundle still use the legacy LOD pose path.
			if (const FPoseValueBundleSnapshot* PoseSnapshot = Impl->GetValueBundleSnapshot())
			{
				ExternalPoseOp.CachedPoseSnapshot = PoseSnapshot;
			}
			else if (const FAnimNextGraphLODPose* LODPose = Impl->GetLODPose())
			{
				if (LODPose->LODPose.IsValid())
				{
					ExternalPoseOp.CachedLODPose = LODPose;
				}
			}
		}
	}

	// Retargeting (when enabled) works against the source skeleton's bind pose
	if (ExternalPoseOp.CachedLODPose != nullptr)
	{
		const FReferencePose* SourceRefPose = ExternalPoseOp.CachedLODPose->LODPose.RefPose;
		if (RetargetMethodOp.IsValid() && SourceRefPose != nullptr)
		{
			if (const USkeletalMesh* SourceMesh = SourceRefPose->SkeletalMesh.Get())
			{
				UAbstractSkeletonSetBinding* SetBinding = nullptr;
				UAbstractSkeletonLabelBinding* LabelBinding = nullptr;
				AbstractSkeleton::FUtils::GetOrCreateDefaultBindings(const_cast<USkeleton*>(SourceMesh->GetSkeleton()), SetBinding, LabelBinding);
				if (SetBinding != nullptr)
				{
					// Requery the cache so binding edits take effect on the next update.
					SourceSchema = SetBinding->GetOrAddAttributeSchema(SourceMesh);
					if (SourceSchema != nullptr)
					{
						ExternalPoseOp.SourceNamedSet = SourceSchema->FindNamedSet(NAME_None);
					}
				}
			}
		}
	}

	if (RetargetMethodOp.IsValid())
	{
		RetargetMethodOp->SetInputPose(ExternalPoseOp.CachedLODPose, ExternalPoseOp.TargetRefPose);
	}
}

#if UAF_TRACE_ENABLED
FString FUAFUseExternalPoseNode::GetDebugName() const
{
	return FString::Printf(TEXT("UseExternalPose: %s"), *NodeDesc->InputPose.GetName().ToString());
}

UStruct* FUAFUseExternalPoseNode::GetDebugStruct() const
{
	return FUAFUseExternalPoseNodeDesc::StaticStruct();
}
#endif

} // namespace UE::UAF
