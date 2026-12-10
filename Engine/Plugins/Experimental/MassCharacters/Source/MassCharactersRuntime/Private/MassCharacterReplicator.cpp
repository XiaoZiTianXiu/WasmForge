// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterReplicator.h"
#include "MassCharacterBubble.h"
#include "MassCharacterFragments.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassCharacterReplicator)

void UMassCharacterReplicator::AddRequirements(FMassEntityQuery& EntityQuery)
{
	FDataHandlerPack::AddRequirements(EntityQuery); 
}

void UMassCharacterReplicator::ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	FDataHandlerPack HandlerPack;
	FMassReplicationSharedFragment* RepSharedFrag = nullptr;

	auto CacheViewsCallback = [&RepSharedFrag, &HandlerPack](FMassExecutionContext& Context)
	{
		HandlerPack.CacheFragmentViews(Context);
			
		RepSharedFrag = &Context.GetMutableSharedFragment<FMassReplicationSharedFragment>();
		check(RepSharedFrag);
	};

	auto AddEntityCallback = [&RepSharedFrag, &HandlerPack](FMassExecutionContext& Context, const int32 EntityIdx, FReplicatedCharacterAgent& InReplicatedAgent, const FMassClientHandle ClientHandle)->FMassReplicatedAgentHandle
	{
		AMassCharacterClientBubbleInfo& CharacterBubbleInfo = RepSharedFrag->GetTypedClientBubbleInfoChecked<AMassCharacterClientBubbleInfo>(ClientHandle);

		HandlerPack.AddEntity(EntityIdx, InReplicatedAgent);

		FMassReplicatedAgentHandle NewAgentHandle = CharacterBubbleInfo.GetCharacterSerializer().Bubble.AddAgent(Context.GetEntity(EntityIdx), InReplicatedAgent);
		CharacterBubbleInfo.ForceNetUpdate();
		return NewAgentHandle;
	};

	auto ModifyEntityCallback = [&RepSharedFrag, &HandlerPack](FMassExecutionContext& Context, const int32 EntityIdx, const EMassLOD::Type LOD, const double Time, const FMassReplicatedAgentHandle Handle, const FMassClientHandle ClientHandle)
	{
		AMassCharacterClientBubbleInfo& CharacterBubbleInfo = RepSharedFrag->GetTypedClientBubbleInfoChecked<AMassCharacterClientBubbleInfo>(ClientHandle);

		FMassCharacterClientBubbleHandler& Bubble = CharacterBubbleInfo.GetCharacterSerializer().Bubble;
		// note that we're not updating the visualization, the HandlerPack will handle that automatically
		// due to struct TReplicationTraits<FReplicatedVisualizationData>::bSkipEntityModification == true
		HandlerPack.ModifyEntity(Handle, EntityIdx, Bubble);

		CharacterBubbleInfo.ForceNetUpdate();
	};

	auto RemoveEntityCallback = [&RepSharedFrag](FMassExecutionContext& Context, const FMassReplicatedAgentHandle Handle, const FMassClientHandle ClientHandle)
	{
		AMassCharacterClientBubbleInfo& CharacterBubbleInfo = RepSharedFrag->GetTypedClientBubbleInfoChecked<AMassCharacterClientBubbleInfo>(ClientHandle);

		CharacterBubbleInfo.GetCharacterSerializer().Bubble.RemoveAgentChecked(Handle);
		CharacterBubbleInfo.ForceNetUpdate();
	};

	CalculateClientReplication<FMassCharacterFastArrayItem>(Context, ReplicationContext, CacheViewsCallback, AddEntityCallback, ModifyEntityCallback, RemoveEntityCallback);
#endif // UE_REPLICATION_COMPILE_SERVER_CODE
}
