// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/RigUnit_RunAnimNode_v1.h"

#include "Component/AnimNextComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFAbstractSkeletonBindingComponent.h"
#include "Module/UAFNotifyDispatcherComponent.h"
#include "UAFLogging.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonUtils.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "ObjectTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_RunAnimNode_v1)

FRunAnimNodeWorkData_v1::~FRunAnimNodeWorkData_v1()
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

FRigUnit_RunAnimNode_v1_Execute()
{
	SCOPED_NAMED_EVENT(UAF_Run_AnimNode, FColor::Orange);

	using namespace UE::UAF;

	const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
	FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();

	if (!ReferencePose.ReferencePose.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - Ref Pose is invalid."));
		return;
	}
	
	if (!AnimNode.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - No Anim Node Selected."));
		return;
	}

	const UE::UAF::FReferencePose& RefPose = ReferencePose.ReferencePose.GetRef<UE::UAF::FReferencePose>();

	if (!RefPose.IsValid())
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Could not run Anim Node - Reference Pose is not valid."));
		return;
	}

	int32 DesiredLOD = LOD;
	if (DesiredLOD == -1)
	{
		DesiredLOD = RefPose.GetSourceLODLevel();
	}

	// TODO: Currently forcing additive flag to false here
	if (Result.LODPose.ShouldPrepareForLOD(RefPose, DesiredLOD, false))
	{
		Result.LODPose.PrepareForLOD(RefPose, DesiredLOD, true, false);
	}

	ensure(Result.LODPose.LODLevel == DesiredLOD);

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

	FUAFAnimGraphUpdateContext Context(ModuleContextData.GetObject(), &ModuleInstance, *WorkData.GCReferences, ExecuteContext.GetDeltaTime());

#if UAF_TRACE_ENABLED
	if (WorkData.DebugInstanceId == 0)
	{
		// Trace an Instance to be the outer containing track in rewind debugger for all the node instance tracks
		// Using this RigUnit's struct type so we can register a custom track details panel to that type in future
		WorkData.DebugInstanceId = FObjectTrace::AllocateInstanceId();
	}

	Context.GetDebugContext().OuterGraphId = WorkData.DebugInstanceId;
	if (Context.GetHostObject())
	{
		Context.GetDebugContext().RecordingTime = FObjectTrace::GetWorldElapsedTime(Context.GetHostObject()->GetWorld());
	}
	TRACE_INSTANCE(ModuleContextData.GetObject(), WorkData.DebugInstanceId, ModuleInstance.GetUniqueId(), FRigUnit_RunAnimNode_v1::StaticStruct(), "UAF Anim Graph");
#endif

	if (WorkData.AnimNodeInstance == nullptr)
	{
		// allocate AnimNode instance
		WorkData.AnimNodeInstance = AnimNode.Get()->CreateInstance(Context);
	}

	TRACE_UAF_MODULE(ModuleInstance);

	if (WorkData.AnimNodeInstance)
	{
		const TArray<FUAFAnimOp*> AnimOpList = UpdateGraph(Context, *WorkData.AnimNodeInstance);

		UAF_TRACE_ANIMOPS(Context, AnimOpList);

		// Use AnimOps to compute our pose
		{
			FUAFSystemOutputComponent& OutputPoseComponent = ModuleInstance.GetOrAddComponent<FUAFSystemOutputComponent>();

			// Note that the skeletal mesh and skeleton can be null
			USkeletalMesh* SkeletalMesh = OutputPoseComponent.GetSkeletalMesh();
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

				if (SetBinding != nullptr && LabelBinding != nullptr)
				{
					FUAFEvaluateValuesArgs EvaluateArgs(ModuleContextData.GetObject(), SetBinding, AttributeSet, SkeletalMesh, DesiredLOD, LabelBinding, AnimOpList, RefPose);

#if UE_ENABLE_DEBUG_DRAWING
					EvaluateArgs.SetDebugDrawInterface(ModuleInstance.GetDebugDrawInterface());
#endif
#if UAF_TRACE_ENABLED
				EvaluateArgs.DebugContext = Context.GetDebugContext();
#endif

					EvaluateValues(EvaluateArgs, Result);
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
			FUAFNotifyEvaluationResult NotifyResult;
			EvaluateNotifies(ModuleContextData.GetObject(), AnimOpList, NotifyResult);
			if (!NotifyResult.Notifies.IsEmpty() || !NotifyResult.PredictedNotifies.IsEmpty())
			{
				// Ensure we have a handler component on the module
				(void)ModuleInstance.GetOrAddComponent<FUAFNotifyDispatcherComponent>();

				// These notifies are dispatched after a later update, which can destroy their sites, so they carry none.
				for (FUAFNotifyDispatchEntry& Entry : NotifyResult.Notifies)
				{
					Entry.InjectionSite = nullptr;
				}
				for (FUAFNotifyDispatchEntry& Entry : NotifyResult.PredictedNotifies)
				{
					Entry.InjectionSite = nullptr;
				}

				auto NotifyDispatchEvent = MakeTraitEvent<FNotifyDispatchEvent>();
				NotifyDispatchEvent->Notifies = MoveTemp(NotifyResult.Notifies);
				NotifyDispatchEvent->PredictedNotifies = MoveTemp(NotifyResult.PredictedNotifies);

				ModuleInstance.QueueOutputTraitEvent(NotifyDispatchEvent);
			}
		}

		// Evaluate sync contributors now while the AnimOps are ready, they will be used in the next update
		EvaluateSyncContributors(AnimOpList);
	}
}
