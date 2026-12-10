// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/RigUnit_RunAnimNode_v2.h"

#include "AssetRegistry/AssetData.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "Module/UAFNotifyDispatcherComponent.h"
#include "Component/AnimNextComponent.h"
#include "UAFLogging.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "ObjectTrace.h"
#include "Graph/VirtualValueBundle_ValueBundle.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"
#include "Variables/UAFVariableOverridesDefs.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_RunAnimNode_v2)

FRunAnimNodeWorkData_v2::~FRunAnimNodeWorkData_v2()
{
	// Clear our instance before we destroy the reference collector
	if (AnimNodeInstance)
	{
		UE::UAF::FUAFAnimGraphUpdateContext Context(nullptr, nullptr, *GCReferences, 0.0f);

#if UAF_TRACE_ENABLED
		Context.GetDebugContext().OuterGraphId = DebugInstanceId;
#endif

		AnimNodeInstance = nullptr;
	}

	GCReferences = nullptr;
}

FString FRigUnit_RunAnimNode_v2::GetUnitSubTitle() const
{
#if WITH_EDITORONLY_DATA
	// Read the base node, not the baked node.
	// With modifiers, the baked node is the outermost modifier, and a modifier can carry an asset of its own.
	const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& BaseNode = AnimNode.GetBase();
	if (const UE::UAF::FUAFAnimNodeDesc* BaseDesc = BaseNode.GetPtr())
	{
		if (const UE::UAF::IUAFAnimNodeDescHasAsset* HasAsset = UE::UAF::Cast<UE::UAF::IUAFAnimNodeDescHasAsset>(BaseDesc))
		{
			const UObject* Asset = HasAsset->GetAsset();
			// A base node hides its asset widget when it has no constant asset to show, such as a motion matching node with bound Databases.
			if (Asset != nullptr && HasAsset->ShowAssetWidget())
			{
				// FAssetData names a Blueprint generated class, such as a Control Rig class, after its Blueprint asset, as the details header does.
				return FAssetData(Asset, FAssetData::ECreationFlags::SkipAssetRegistryTagsGathering).AssetName.ToString();
			}
		}

		return BaseNode.GetScriptStruct()->GetDisplayNameText().ToString();
	}
#endif

	return FString();
}

FRigUnit_RunAnimNode_v2_Execute()
{
	SCOPED_NAMED_EVENT(UAF_Run_AnimNode, FColor::Orange);

	using namespace UE::UAF;

	const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
	FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();

#if UAF_VARIABLE_OVERRIDES_ENABLED
	// Internal and Local overrides are written right before running anim nodes.
	// note: this means effects of those overrides during the system rigvm update may not be visible (eg where one internal variable affects the computation of another),
	//       and changes to those variables during the anim node update will not be prevented.
	if (const UUAFComponent* OverrideHost = Cast<UUAFComponent>(ModuleContextData.GetObject()))
	{
		OverrideHost->ApplyVariableOverrides(ModuleInstance, UE::UAF::Debug::EVariableOverrideApplyPhase::InstanceScopes);
	}
#endif

	if (!AnimNode.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - No Anim Node Selected."));
		return;
	}

	FUAFSystemOutputComponent& OutputComponent = ModuleInstance.GetOrAddComponent<FUAFSystemOutputComponent>();
	FDataHandle RefPoseDataHandle = OutputComponent.GetRefPose().ReferencePose;
	if (!RefPoseDataHandle.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - Ref Pose is invalid."));
		return;
	}

	const UE::UAF::FReferencePose& RefPose = RefPoseDataHandle.GetRef<UE::UAF::FReferencePose>();

	if (!RefPose.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - Reference Pose is not valid."));
		return;
	}

	const int32 DesiredLOD = RefPose.GetSourceLODLevel();

	FAnimNextGraphLODPose GraphPose;
	// TODO: Currently forcing additive flag to false here
	GraphPose.LODPose.PrepareForLOD(RefPose, DesiredLOD, true, false);

	ensure(GraphPose.LODPose.LODLevel == DesiredLOD);

	// Internally we use memstack allocation, so we need a mark here
	FMemStack& MemStack = FMemStack::Get();
	FMemMark MemMark(MemStack);

	// We allocate a dummy buffer to trigger the allocation of a large chunk if this is the first mark
	// This reduces churn internally by avoiding a chunk to be repeatedly allocated and freed as we push/pop marks
	MemStack.Alloc(size_t(FPageAllocator::SmallPageSize) + 1, 16);

	if (WorkData.GCReferences == nullptr)
	{
		WorkData.GCReferences = MakeShared<FUAFAnimNodeReferenceCollector>();
	}

	// Allocate some scratch space on the stack for our graph traversal
	// This way, small graphs won't have to allocate anything
	// Note: Scratch Memory created before context so that context destructor doesn't read released data
	uint8 ScratchMemory[4096];

	FUAFAnimGraphUpdateContext Context(ModuleContextData.GetObject(), &ModuleInstance, *WorkData.GCReferences, ExecuteContext.GetDeltaTime());
	Context.GetStackAllocator().AddScratchBlock(ScratchMemory, sizeof(ScratchMemory));
	
	if (WorkData.AnimNodeInstance == nullptr)
	{
		// allocate AnimNode instance
		WorkData.AnimNodeInstance = AnimNode.Get()->CreateInstance(Context);
	}

#if UAF_TRACE_ENABLED
	if (WorkData.DebugInstanceId == 0)
	{
		// Trace an Instance to be the outer containing track in rewind debugger for all the node instance tracks
		// Using this RigUnit's struct type so we can register a custom track details panel to that type in future
		WorkData.DebugInstanceId = FObjectTrace::AllocateInstanceId();
	}

	FUAFAnimDebugContext& DebugContext = Context.GetDebugContext();
	DebugContext.OuterGraphId = WorkData.DebugInstanceId;
	if (Context.GetHostObject())
	{
		DebugContext.RecordingTime = FObjectTrace::GetWorldElapsedTime(Context.GetHostObject()->GetWorld());
	}

	TRACE_INSTANCE(ModuleContextData.GetObject(), WorkData.DebugInstanceId, ModuleInstance.GetUniqueId(), FRigUnit_RunAnimNode_v2::StaticStruct(), "Run Anim Node");

	// trace a root property, on the Run Anim Node instance which refers to the root node instance
	// This will cause the entire node hierarchy to display in the details for this track as nodes trace references to their children
	if (WorkData.AnimNodeInstance)
	{
		FUAFAnimStructDebugProperties RootNode;
		RootNode.Id = WorkData.AnimNodeInstance->GetDebugInstanceId();
		RootNode.GraphInstanceId = WorkData.DebugInstanceId;
		UAF_TRACE_ANIM_VALUE(DebugContext, WorkData.DebugInstanceId, "RootNode", FStructView::Make(RootNode));
	}
#endif


	TRACE_UAF_MODULE(ModuleInstance);

	if (WorkData.AnimNodeInstance)
	{
#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
		TArray<FUAFAnimOp*> AnimOpList;
		if (bEnableAnimNodeClusters)
		{
			AnimOpList = UpdateGraphWithClusters(Context, *WorkData.AnimNodeInstance);
			WorkData.bUsingClusters = true;
		}
		else
		{
			if (WorkData.bUsingClusters)
			{
				DestroyClusters(*WorkData.AnimNodeInstance);
				WorkData.bUsingClusters = false;
			}

			AnimOpList = UpdateGraph(Context, *WorkData.AnimNodeInstance);
		}
#else
		const TArray<FUAFAnimOp*> AnimOpList = UpdateGraph(Context, *WorkData.AnimNodeInstance);
#endif
		
		UAF_TRACE_ANIMOPS(Context, AnimOpList);

		const UAbstractSkeletonLabelBinding* EvaluatedLabelBinding = nullptr;

		// Use AnimOps to compute our pose
		{
			// Note that the skeletal mesh and skeleton can be null
			USkeletalMesh* SkeletalMesh = OutputComponent.GetSkeletalMesh();
			USkeleton* Skeleton = SkeletalMesh != nullptr ? SkeletalMesh->GetSkeleton() : nullptr;

			if (Skeleton != nullptr)
			{
				FUAFAbstractSkeletonBindingComponent& BindingComponent = ModuleInstance.GetOrAddComponent<FUAFAbstractSkeletonBindingComponent>();

				UAbstractSkeletonSetBinding* SetBinding = nullptr;
				UAbstractSkeletonLabelBinding* LabelBinding = nullptr;

				if (const UUAFComponent* UAFComponent = Cast<UUAFComponent>(ModuleContextData.GetObject()))
				{
					SetBinding = UAFComponent->GetSetBinding();
					LabelBinding = UAFComponent->GetLabelBinding();
				}
				else
				{
					SetBinding = BindingComponent.GetSetBinding();
					LabelBinding = BindingComponent.GetLabelBinding();
				}

				if (SetBinding == nullptr || LabelBinding == nullptr)
				{
					UAbstractSkeletonSetBinding* DefaultSetBinding = nullptr;
					UAbstractSkeletonLabelBinding* DefaultLabelBinding = nullptr;
					UE::UAF::AbstractSkeleton::FUtils::GetOrCreateDefaultBindings(Skeleton, DefaultSetBinding, DefaultLabelBinding);

					SetBinding = SetBinding != nullptr ? SetBinding : DefaultSetBinding;
					LabelBinding = LabelBinding != nullptr ? LabelBinding : DefaultLabelBinding;
				}

				BindingComponent.SetSetBinding(SetBinding);
				BindingComponent.SetLabelBinding(LabelBinding);

				EvaluatedLabelBinding = LabelBinding;

				if (SetBinding != nullptr && LabelBinding != nullptr)
				{
					FUAFEvaluateValuesArgs EvaluateArgs(ModuleContextData.GetObject(), SetBinding, AttributeSet, SkeletalMesh, DesiredLOD, LabelBinding, AnimOpList, RefPose);

#if UE_ENABLE_DEBUG_DRAWING
					EvaluateArgs.SetDebugDrawInterface(ModuleInstance.GetDebugDrawInterface());
#endif
#if UAF_TRACE_ENABLED
				EvaluateArgs.DebugContext = Context.GetDebugContext();
#endif

					EvaluateValues(EvaluateArgs, GraphPose);
				}
			}
			else
			{
				// If we have no skeletal mesh or skeleton, we output nothing
			}
		}

		// Now that everything has updated and we've computed our values, we know for certain every blend weight
		
		// Use AnimOps to evaluate our notifies
		{
			FUAFNotifyDispatcherComponent& Dispatcher = ModuleInstance.GetOrAddComponent<FUAFNotifyDispatcherComponent>();

			FUAFNotifyEvaluationResult NotifyResult;
			EvaluateNotifies(ModuleContextData.GetObject(), AnimOpList, NotifyResult);
			if (!NotifyResult.Notifies.IsEmpty() || !NotifyResult.PredictedNotifies.IsEmpty())
			{
				auto NotifyDispatchEvent = MakeTraitEvent<FNotifyDispatchEvent>();
				NotifyDispatchEvent->Notifies = MoveTemp(NotifyResult.Notifies);
				NotifyDispatchEvent->PredictedNotifies = MoveTemp(NotifyResult.PredictedNotifies);

				// Populate PendingPointEntries & PendingSpanEntries now before we handle notifies within this anim node update
				Dispatcher.OnTraitEvent(*NotifyDispatchEvent);
			}

			// Expose the live pose and the binding it was evaluated with for bone-label bindings. Guard clears both on return.
			TGuardValue<FUAFNotifyEvaluationContext> EvaluationContextGuard(Dispatcher.CurrentEvaluationContext, { &GraphPose, EvaluatedLabelBinding });

			// Always have the Dispatcher handle notifies. This is how we achieve notify span end events.
			const float DeltaTime = ExecuteContext.GetDeltaTime<float>();
			Dispatcher.HandleNotifies(DeltaTime);
		}

		// Evaluate sync contributors now while the AnimOps are ready, they will be used in the next update
		EvaluateSyncContributors(AnimOpList);
	}

	// Move our output pose into the result
	Result.SetAs<FVirtualValueBundle_ValueBundle>(MoveTemp(GraphPose));
}
