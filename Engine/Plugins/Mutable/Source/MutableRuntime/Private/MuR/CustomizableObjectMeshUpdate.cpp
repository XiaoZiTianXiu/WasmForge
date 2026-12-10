// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
CustomizableObjectMeshUpdate.cpp: Helpers to stream in CustomizableObject skeletal mesh LODs.
=============================================================================*/


#include "MuR/CustomizableObjectMeshUpdate.h"

#include "Components/SkinnedMeshComponent.h"

#include "MuR/CustomizableObjectSkeletalMesh.h"

#include "MuR/Model.h"
#include "MuR/MeshBufferSet.h"
#include "MuR/MutableTaskGraph.h"
#include "MuR/MutableRuntimeModule.h"
#include "MuR/MutableTrace.h"
#include "MuR/ProgramCache.h"
#include "MuR/SkeletalMeshConversionUtils.h"

#include "Containers/Ticker.h"
#include "ContentStreaming.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "MuR/LOD.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Streaming/RenderAssetUpdate.inl"
#include "Rendering/SkeletalMeshRenderData.h"

template class TRenderAssetUpdate<FSkelMeshUpdateContext>;

#define UE_MUTABLE_UPDATE_MESH_REGION		TEXT("Task_Mutable_UpdateMesh")

static TAutoConsoleVariable<bool> CVarRollbackCancelLODStreamingOnInitFailure(
	TEXT("Mutable.Rollback.CancelLODStreamingOnInitFailure"),
	true,
	TEXT("If true, when a streamed LOD fails to initialize its render data, the streamer stops requesting that LOD and the more detailed ones until the mesh is regenerated. If false, the streamer keeps requesting it."),
	ECVF_Default);

FCustomizableObjectMeshStreamIn::FCustomizableObjectMeshStreamIn(
	const UCustomizableObjectSkeletalMesh* InMesh,
	EThreadType CreateResourcesThread,
	bool bInClearWorkingMemoryOnUpdateEnd) :
	FSkeletalMeshStreamIn(InMesh, CreateResourcesThread)
{
	check(InMesh->MeshContext && InMesh->MeshContext->System);

	UpdateContext = MakeShared<FMutableMeshUpdateContext>();

	UpdateContext->MeshContext = InMesh->MeshContext;
	UpdateContext->CurrentFirstLODIdx = CurrentFirstLODIdx;
	UpdateContext->PendingFirstLODIdx = PendingFirstLODIdx;
	UpdateContext->bClearWorkingMemoryOnUpdateEnd = bInClearWorkingMemoryOnUpdateEnd;
	
	PushTask(FContext(InMesh, TT_None), TT_Async, SRA_UPDATE_CALLBACK(DoInitiate), TT_None, nullptr);
}


void FCustomizableObjectMeshStreamIn::OnUpdateMeshFinished()
{
	if (!IsCancelled())
	{
		check(TaskSynchronization.GetValue() > 0)

		// At this point task synchronization would hold the number of pending requests.
		TaskSynchronization.Decrement();

		// The tick here is intended to schedule the success or cancel callback.
		// Using TT_None ensure gets which could create a dead lock.
		Tick(FSkeletalMeshUpdate::TT_None);
	}
	else // if IsCancelled
	{
		UpdateContext->SkeletalMeshes.Empty();
	}
}


void FCustomizableObjectMeshStreamIn::Abort()
{
	if (!IsCancelled() && !IsCompleted())
	{
		FSkeletalMeshStreamIn::Abort();

		// At this point task synchronization might hold the number of pending requests.
		TaskSynchronization.Set(0);
	}
	else
	{
		FSkeletalMeshStreamIn::Abort();
	}
}


void FCustomizableObjectMeshStreamIn::DoInitiate(const FContext& Context)
{
	check(Context.CurrentThread == TT_Async);

	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::DoInitiate)
	
	// Launch MutableTask
	RequestMeshUpdate(Context);

	PushTask(Context, TT_Async, SRA_UPDATE_CALLBACK(DoConvertResources), TT_Async, SRA_UPDATE_CALLBACK(DoCancel));
}


void FCustomizableObjectMeshStreamIn::DoConvertResources(const FContext& Context)
{
	check(Context.CurrentThread == TT_Async);

	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::DoConvertResources)

	bool bMarkRenderStateDirty = false;
	ConvertMesh(Context, bMarkRenderStateDirty);

	if (bMarkRenderStateDirty)
	{
		PushTask(Context, TT_GameThread, SRA_UPDATE_CALLBACK(MarkRenderStateDirty), (EThreadType)Context.CurrentThread, SRA_UPDATE_CALLBACK(DoCancel));
	}
	else
	{
		PushTask(Context, CreateResourcesThread, SRA_UPDATE_CALLBACK(DoCreateBuffers), static_cast<EThreadType>(Context.CurrentThread), SRA_UPDATE_CALLBACK(DoCancel));
	}
}


void FCustomizableObjectMeshStreamIn::DoCreateBuffers(const FContext& Context)
{
	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::DoCreateBuffers)

	CreateBuffers(Context);

	check(!TaskSynchronization.GetValue());

	// We cannot cancel once DoCreateBuffers has started executing, as there's an RHICmdList that must be submitted.
	// Pass the same callback for both task and cancel.
	PushTask(Context, 
		TT_Render, SRA_UPDATE_CALLBACK(DoFinishUpdate), 
		TT_Render, SRA_UPDATE_CALLBACK(DoFinishUpdate));
}


namespace impl
{
	void Task_Mutable_UpdateMesh_End(const TSharedPtr<FMutableMeshUpdateContext>& UpdateContext, TRefCountPtr<FCustomizableObjectMeshStreamIn>& StreamingTask)
	{
		MUTABLE_CPUPROFILER_SCOPE(Task_Mutable_UpdateMesh_End);
		
		// End update
		const bool bClearRoms = UpdateContext->bClearWorkingMemoryOnUpdateEnd;
		const bool bFreeCache = true;
		UpdateContext->MeshContext->System->EndUpdate(UpdateContext->MeshContext->LiveInstance, bClearRoms, bFreeCache);

		StreamingTask->OnUpdateMeshFinished();
		
		TRACE_END_REGION(UE_MUTABLE_UPDATE_MESH_REGION);
	}

	
	void Task_Mutable_UpdateMesh_Loop(
		const TSharedPtr<FMutableMeshUpdateContext>& UpdateContext,
		TRefCountPtr<FCustomizableObjectMeshStreamIn>& Task,
		int32 LODIndex)
	{
		MUTABLE_CPUPROFILER_SCOPE(Task_Mutable_UpdateMesh_Loop);

		if (Task->IsCancelled() || LODIndex == UpdateContext->CurrentFirstLODIdx + UpdateContext->AssetLODBias)
		{
			Task_Mutable_UpdateMesh_End(UpdateContext, Task);
			return;
		}

		const uint16 ExecutionOptions = UE::Mutable::Private::SkeletalMeshOptionsPack(false, LODIndex, 0, 0, 0);
		UE::Tasks::TTask<UE::Mutable::Private::FGetSkeletalMeshResult> GetMeshTask = UpdateContext->MeshContext->System->GetSkeletalMesh({}, UpdateContext->MeshContext->LiveInstance, UpdateContext->MeshContext->SkeletalMeshAddress, ExecutionOptions);

		UE::Tasks::AddNested(UE::Tasks::Launch(TEXT("Task_MutableGetMeshes_GetSkeletalMesh_Post"), [=]() mutable
			{
				const UE::Mutable::Private::FGetSkeletalMeshResult& Result = GetMeshTask.GetResult();
				if (!Result.bWasOperationSuccessful)
				{
					UpdateContext->FailedLODIndex = LODIndex;
					Task_Mutable_UpdateMesh_End(UpdateContext, Task);
					return;
				}

				check(Result.MutableSkeletalMesh);

				UpdateContext->SkeletalMeshes[LODIndex] = Result.MutableSkeletalMesh;

				Task_Mutable_UpdateMesh_Loop(UpdateContext, Task, LODIndex + 1);
			},
			GetMeshTask,
			LowLevelTasks::ETaskPriority::Inherit));
	}

	
	void Task_Mutable_UpdateMesh(const TSharedPtr<FMutableMeshUpdateContext> UpdateContext, TRefCountPtr<FCustomizableObjectMeshStreamIn>& Task)
	{
		MUTABLE_CPUPROFILER_SCOPE(Task_Mutable_UpdateMesh);

		if (Task->IsCancelled())
		{
			return;
		}

		TRACE_BEGIN_REGION(UE_MUTABLE_UPDATE_MESH_REGION);

		TSharedPtr<UE::Mutable::Private::FSystem> System = UpdateContext->MeshContext->System;
		TSharedRef<UE::Mutable::Private::FLiveInstance> LiveInstance = UpdateContext->MeshContext->LiveInstance;

#if WITH_EDITOR
		const TSharedPtr<const UE::Mutable::Private::FModel, ESPMode::ThreadSafe> Model = LiveInstance->Model;
		// Recompiling a CO in the editor will invalidate the previously generated Model. Check that it is valid before accessing the streamed data.
		if (!Model || !Model->IsValid())
		{
			TRACE_END_REGION(UE_MUTABLE_UPDATE_MESH_REGION);
			Task->Abort();
			return;
		}
#endif
		
		// Prevent the usage of the already cached elements by fully clearing the cache.
		if (!CVarRollbackReuseProgramCacheBetweenUpdates.GetValueOnAnyThread())
		{
			LiveInstance->Cache->Clear(UE::Mutable::Private::FProgramCache::EClearFlags::Full);
		}

		UpdateContext->SkeletalMeshes.SetNum(UpdateContext->CurrentFirstLODIdx + UpdateContext->AssetLODBias);

		Task_Mutable_UpdateMesh_Loop(UpdateContext, Task, UpdateContext->PendingFirstLODIdx + UpdateContext->AssetLODBias);
	}
	
} // namespace


void FCustomizableObjectMeshStreamIn::RequestMeshUpdate(const FContext& Context)
{
	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::RequestMeshUpdate)
	
	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*GetNameSafe(Context.Mesh))

	if (IsCancelled())
	{
		return;
	}

	check(UpdateContext.IsValid());

	TSharedPtr<FMutableTaskGraph> TaskGraph = UpdateContext->MeshContext->System->GetTaskGraph();

	if (!TaskGraph)
	{
		Abort();
		return;
	}

#if WITH_EDITOR
	// Recompiling a CO in the editor will invalidate the previously generated Model. Check that it is valid before accessing the streamed data.
	const TSharedPtr<const UE::Mutable::Private::FModel> Model = UpdateContext->MeshContext->LiveInstance->Model;
	if (!Model || !Model->IsValid())
	{
		Abort();
		return;
	}
#endif

	UpdateContext->AssetLODBias = Context.AssetLODBias;

	TaskSynchronization.Increment();

	TaskGraph->AddMeshStreamingTask(TEXT("Mutable_MeshUpdate"), 
	[SharedUpdateContext = UpdateContext, RefThis = TRefCountPtr<FCustomizableObjectMeshStreamIn>(this)]() mutable
	{
		impl::Task_Mutable_UpdateMesh(SharedUpdateContext, RefThis);
	});
	
	if (IsCancelled() && TaskSynchronization.GetValue() > 0)
	{
		TaskSynchronization.Set(0);
	}
}


void FCustomizableObjectMeshStreamIn::CancelLODStreamingFrom(const UCustomizableObjectSkeletalMesh* Mesh, int32 FailedLODIdx)
{
	ExecuteOnGameThread(UE_SOURCE_LOCATION, [WeakMesh = TWeakObjectPtr<const UCustomizableObjectSkeletalMesh>(Mesh), FailedLODIdx]()
	{
		if (UCustomizableObjectSkeletalMesh* StreamedMesh = const_cast<UCustomizableObjectSkeletalMesh*>(WeakMesh.Get()))
		{
			FStreamableRenderResourceState& State = StreamedMesh->CachedSRRState;
			const int32 NumLODsLessDetailedThanFailed = State.MaxNumLODs - FailedLODIdx - 1;
			State.NumNonOptionalLODs = static_cast<uint8>(FMath::Max<int32>(FMath::Min<int32>(State.NumNonOptionalLODs, NumLODsLessDetailedThanFailed), State.NumResidentLODs));
		}
	});
}

void FCustomizableObjectMeshStreamIn::ConvertMesh(const FContext& Context, bool& bOutMarkRenderStateDirty)
{
	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::ConvertMesh);

	check(!TaskSynchronization.GetValue());

	const UCustomizableObjectSkeletalMesh* Mesh = Cast<UCustomizableObjectSkeletalMesh>(Context.Mesh);
	FSkeletalMeshRenderData* RenderData = Context.RenderData;
	if (IsCancelled() || !Mesh || !RenderData)
	{
		return;
	}

	if (UpdateContext->FailedLODIndex != INDEX_NONE)
	{
		UE_LOGF(LogMutableCore, Warning, "Failed to generate LOD %d of %ls, its data may not be available. Cancelling the LOD streaming request.", UpdateContext->FailedLODIndex, *GetNameSafe(Mesh));

		// The streamer would request the same LODs again. Stop it from requesting the failed LOD and the more detailed ones, until the mesh is regenerated.
		CancelLODStreamingFrom(Mesh, UpdateContext->FailedLODIndex - Context.AssetLODBias);

		Abort();
		return;
	}

	for (int32 LODIndex = PendingFirstLODIdx; LODIndex < CurrentFirstLODIdx; ++LODIndex)
	{
		const int32 LODIndexAbsolute = LODIndex + Context.AssetLODBias;

		UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh> SkeletalMesh = UpdateContext->SkeletalMeshes[LODIndexAbsolute];
		if (!SkeletalMesh || !SkeletalMesh->LODs.IsValidIndex(LODIndexAbsolute))
		{
			Abort();
			return;
		}

		UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FLOD> LOD = SkeletalMesh->LODs[LODIndexAbsolute];

		if (!LOD || LOD->Meshes.IsEmpty())
		{
			//check(false);
			Abort();
			return;
		}

		int32 NumValidMeshSections = 0;
		for (const UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FMesh>& MutableMesh : LOD->Meshes)
		{
			if (MutableMesh && MutableMesh->GetVertexCount() > 0 && MutableMesh->GetIndexCount() > 0 && MutableMesh->GetSurfaceCount() > 0)
			{
				check(MutableMesh->GetSurfaceCount() == 1);
				check(MutableMesh->GetVertexBuffers().IsDescriptor() == false);
				++NumValidMeshSections;
			}
		}

		if (NumValidMeshSections == 0)
		{
			Abort();
			return;
		}

		FSkeletalMeshLODRenderData& LODResource = *Context.LODResourcesView[LODIndex];
		
		TArray<int32, TInlineAllocator<16>> RenderToMutableMeshIndexMap;
		{
			const int32 NumRenderSections = LODResource.RenderSections.Num();
			RenderToMutableMeshIndexMap.Init(INDEX_NONE, NumRenderSections);
			
			TArray<uint32>& SurfaceIDs = UpdateContext->MeshContext->SurfaceIDs[LODIndexAbsolute];
			check(SurfaceIDs.Num() == NumRenderSections);

			for (int32 SectionIndex = 0; SectionIndex < NumRenderSections; ++SectionIndex)
			{
				const int32 SurfaceID = SurfaceIDs[SectionIndex];
				
				RenderToMutableMeshIndexMap[SectionIndex] = LOD->Meshes.IndexOfByPredicate(
				[SurfaceID](const UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FMesh>& MutableMesh)
				{
					return MutableMesh && MutableMesh->GetSurfaceCount() == 1 && MutableMesh->GetSurfaceId(0) == SurfaceID;
				});
			}
		}

		// TODO bIsStreaming
		constexpr bool bIsStreaming = true;

		bool bLODRenderSectionsModified = false;
		const bool bInitSuccess = UE::Mutable::Private::SkeletalMeshConversionUtils::InitSkeletalMeshLODRenderData(*(const_cast<USkeletalMesh*>(Context.Mesh)), *SkeletalMesh, LODIndexAbsolute, bIsStreaming, bLODRenderSectionsModified, RenderToMutableMeshIndexMap);
		if (!bInitSuccess)
		{
			if (CVarRollbackCancelLODStreamingOnInitFailure.GetValueOnAnyThread())
			{
				// Retrying would fail the same way.
				CancelLODStreamingFrom(Mesh, LODIndex);
			}

			Abort();
			return;
		}

		if (bLODRenderSectionsModified)
		{
			check(LODIndexAbsolute >= 0 && LODIndexAbsolute < MAX_MESH_LOD_COUNT);
			UpdateContext->MeshContext->AddPendingRenderStateDirtyLODs(1u << LODIndexAbsolute);
		}

		// Notify even if this request modified nothing: a previous request may have modified these sections and been
		// cancelled before its notification reached the primitives.
		bOutMarkRenderStateDirty |= UpdateContext->MeshContext->HasPendingRenderStateDirtyLODs();
	}

	// Clear MeshUpdate data
	UpdateContext->SkeletalMeshes.Empty();
}


void FCustomizableObjectMeshStreamIn::MarkRenderStateDirty(const FContext& Context)
{
	MUTABLE_CPUPROFILER_SCOPE(FCustomizableObjectMeshStreamIn::ModifyRenderData);

	check(Context.CurrentThread == TT_GameThread);
	
	const USkeletalMesh* Mesh = Context.Mesh;
	FSkeletalMeshRenderData* RenderData = Context.RenderData;
	
	if (!IsCancelled() && Mesh && RenderData)
	{
		TArray<const IPrimitiveComponent*> Components;
		IStreamingManager::Get().GetRenderAssetStreamingManager().GetAssetComponents(Mesh, Components);

		for (const IPrimitiveComponent* ConstComponent : Components)
		{
			IPrimitiveComponent* Component = const_cast<IPrimitiveComponent*>(ConstComponent);
			Component->MarkRenderStateDirty();
		}

		// Only treat the notification as delivered if it actually reached the primitives. Recreating their render state
		// is what re-reads the modified sections, and GetAssetComponents returns nothing when the simple streamable
		// asset manager is enabled or the mesh is not registered for streaming.
		if (!Components.IsEmpty())
		{
			UpdateContext->MeshContext->ClearPendingRenderStateDirtyLODs();
		}
	}
	else
	{
		Abort();
	}
	
	PushTask(Context, CreateResourcesThread, SRA_UPDATE_CALLBACK(DoCreateBuffers), (EThreadType)TT_Async, SRA_UPDATE_CALLBACK(DoCancel));
}
