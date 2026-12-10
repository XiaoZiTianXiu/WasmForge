// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_UAFMoverRunAnimNode.h"

#include "Misc/Crc.h"
#include "Misc/MemStack.h"
#include "Module/AnimNextModuleContextData.h"
#include "Module/AnimNextModuleInstance.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAFLogging.h"
#include "UAFMoverTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_UAFMoverRunAnimNode)

namespace UE::UAF::Mover
{
	static bool CaptureAnimNodeState(const FAnimNextExecuteContext& ExecuteContext, const FRunAnimNodeWorkData_v2& WorkData, FUAFAnimNodeStateSnapshot& OutSnapshot)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNode_Capture);

		FUAFAnimNode* RootNode = WorkData.AnimNodeInstance.GetReference();
		if (RootNode == nullptr)
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("Run Anim Node With Mover Snapshot has no anim node tree to capture. The update it just ran built nothing, so there is no state to take."));
			return false;
		}

		OutSnapshot.NodeData.Reset();
		FUAFNetArchive Writer(OutSnapshot.NodeData, /* bInIsSaving = */ true);
		SaveAnimNodeState(Writer, *RootNode);
		return true;
	}

	// Cloning and releasing the outgoing tree both require a live update context. This function creates one around the
	// swap because Run Anim Node's context is local to its Execute call. Destroying the outgoing tree here is safe
	// because it has not pre-updated against this context (see FUAFAnimNode::QueueForDestruction).
	static bool RestoreAnimNodeState(const FAnimNextExecuteContext& ExecuteContext, FRunAnimNodeWorkData_v2& WorkData, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& RestoredDescs, FUAFAnimNodeStateSnapshot& InSnapshot)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNode_Restore);

		const FAnimNextModuleContextData& ModuleContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();
		FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();

		if (WorkData.GCReferences == nullptr)
		{
			// Restoring on the first update is valid. Run Anim Node reuses a collector it finds from a previous run.
			WorkData.GCReferences = MakeShared<FUAFAnimNodeReferenceCollector>();
		}

		TArray<TInstancedStruct<FUAFAnimNodeDesc>> LoadedDescs;
		{
			// Construction allocates from the mem stack, hence the mark
			FMemMark MemMark(FMemStack::Get());
			FUAFAnimGraphUpdateContext Context(ModuleContextData.GetObject(), &ModuleInstance, *WorkData.GCReferences, 0.0f);

			FUAFNetArchive Reader(InSnapshot.NodeData, /* bInIsSaving = */ false);

			FUAFAnimNodePtr ClonedRoot;
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNode_Restore_CloneTree);
				ClonedRoot = CloneAnimNodeTree(Reader, Context, LoadedDescs);
			}
			if (!ClonedRoot.IsValid())
			{
				return false;
			}

			// The outgoing tree goes with the update context at the end of this block
			TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNode_Restore_SwapAndDestroyOutgoingTree);
			WorkData.AnimNodeInstance = MoveTemp(ClonedRoot);

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
			// The rebuilt tree has no clusters yet, so let the update below build them from scratch
			WorkData.bUsingClusters = false;
#endif
		}

		// Assign only after the context is destroyed, because that destroys the outgoing tree, which may point into the loaded descriptors.
		RestoredDescs = MoveTemp(LoadedDescs);

		return true;
	}
}

FRigUnit_UAFMoverRunAnimNode_Execute()
{
	using namespace UE::UAF;

	TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNodeWithMoverSnapshot);

	bSuccess = true;

	// The snapshot entry for this step, reached through the step context. A context from another run or from outside
	// a Mover step resolves to null.
	const FUAFMoverStepContext* Step = Context.IsInStep() ? &Context : nullptr;
	FUAFAnimNodeStateSnapshot* Snapshot = Step ? Step->Snapshot : nullptr;
	if (Snapshot == nullptr)
	{
		UAF_RIGUNIT_LOG(Warning, TEXT("Run Anim Node With Mover Snapshot is not running inside a Mover step. Wire it the Context parameter of the step's event."));
		bSuccess = false;
		LastCapturedFrame = INDEX_NONE;
		LastCapturedCrc = 0;
	}
	else if (Snapshot->IsValid())
	{
		// The tree already matches the snapshot when this unit captured its bytes at the same frame and nothing has
		// run since. A server snapshot for the same frame may have different bytes and is restored.
		const bool bTreeIsCurrent = LastCapturedFrame != INDEX_NONE
			&& LastCapturedFrame == Step->SnapshotCapturedFrame
			&& LastCapturedCrc == FCrc::MemCrc32(Snapshot->NodeData.GetData(), Snapshot->NodeData.Num())
			&& WorkData.AnimNodeInstance.GetReference() != nullptr;
		if (!bTreeIsCurrent && !Mover::RestoreAnimNodeState(ExecuteContext, WorkData, RestoredDescs, *Snapshot))
		{
			bSuccess = false;
		}
	}

	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UAFMover_RunAnimNode_Update);
		FRigUnit_RunAnimNode_v2::StaticExecute(ExecuteContext, AnimNode, AttributeSet, Result, WorkData);
	}

	if (Snapshot != nullptr)
	{
		if (Mover::CaptureAnimNodeState(ExecuteContext, WorkData, *Snapshot))
		{
			LastCapturedFrame = Step->TimeStep.ServerFrame;
			LastCapturedCrc = FCrc::MemCrc32(Snapshot->NodeData.GetData(), Snapshot->NodeData.Num());
		}
		else
		{
			Snapshot->NodeData.Reset();
			LastCapturedFrame = INDEX_NONE;
			LastCapturedCrc = 0;
			bSuccess = false;
		}
	}
}
