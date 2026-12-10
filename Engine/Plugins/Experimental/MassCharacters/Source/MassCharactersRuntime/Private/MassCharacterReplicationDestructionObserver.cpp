// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterReplicationDestructionObserver.h"
#include "MassCharacterBubble.h"
#include "MassCharacterReplicator.h"
#include "MassExecutionContext.h"
#include "MassReplicationFragments.h"
#include "MassReplicationSubsystem.h"
#include "MassReplicationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassCharacterReplicationDestructionObserver)

UMassCharacterReplicationDestructionObserver::UMassCharacterReplicationDestructionObserver()
	: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Server);
	ObservedTypes.Add(FMassReplicatedAgentFragment::StaticStruct());
	ObservedOperations = EMassObservedOperationFlags::DestroyEntity;
	// Match UMassReplicationEntityDestructionObserver: bubble mutation must stay on the game
	// thread so we don't race the replication processor.
	bRequiresGameThreadExecution = true;
}

void UMassCharacterReplicationDestructionObserver::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddSubsystemRequirement<UMassReplicationSubsystem>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSharedRequirement<FMassReplicationSharedFragment>(EMassFragmentAccess::ReadWrite);
	
	// Restrict to chunks whose replicator is ours.
	EntityQuery.SetChunkFilter([](const FMassExecutionContext& Context)
	{
		const FMassReplicationSharedFragment& Shared = Context.GetSharedFragment<FMassReplicationSharedFragment>();
		return Shared.CachedReplicator && Shared.CachedReplicator->IsA<UMassCharacterReplicator>();
	});
}

void UMassCharacterReplicationDestructionObserver::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
	{
		UMassReplicationSubsystem& Subsystem = Context.GetMutableSubsystemChecked<UMassReplicationSubsystem>();
		FMassReplicationSharedFragment& Shared = Context.GetMutableSharedFragment<FMassReplicationSharedFragment>();

		const TArray<FMassClientHandle>& ClientHandles = Subsystem.GetClientReplicationHandles();
		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FMassEntityHandle EntityHandle = Context.GetEntity(EntityIt);
			for (const FMassClientHandle ClientHandle : ClientHandles)
			{
				if (!Subsystem.IsValidClientHandle(ClientHandle))
				{
					continue;
				}

				FMassClientReplicationInfo* ClientInfo = Subsystem.GetMutableClientReplicationInfo(ClientHandle);
				if (ClientInfo == nullptr)
				{
					continue;
				}

				FMassReplicatedAgentData* AgentDataPtr = ClientInfo->AgentsData.Find(EntityHandle);
				if (AgentDataPtr == nullptr || !AgentDataPtr->Handle.IsValid())
				{
					continue;
				}

				// Drain the character bubble eagerly so removal happens even when the
				// archetype no longer has chunks to drive UMassReplicationProcessor's deferred
				// cleanup. Invalidating the AgentData makes the engine's tail loop and outer
				// cleanup loop both no-op for this entry, so there is no double-remove.
				AMassCharacterClientBubbleInfo& BubbleInfo = Shared.GetTypedClientBubbleInfoChecked<AMassCharacterClientBubbleInfo>(ClientHandle);
				BubbleInfo.GetCharacterSerializer().Bubble.RemoveAgentChecked(AgentDataPtr->Handle);
				BubbleInfo.ForceNetUpdate();
				AgentDataPtr->Invalidate();
			}
		}
	});
#endif // UE_REPLICATION_COMPILE_SERVER_CODE
}
