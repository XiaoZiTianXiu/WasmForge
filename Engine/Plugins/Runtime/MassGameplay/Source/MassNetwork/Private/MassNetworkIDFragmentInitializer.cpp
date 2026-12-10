// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassNetworkIDFragmentInitializer.h"
#include "MassNetworkFragments.h"
#include "MassNetworkSubsystem.h"
#include "MassExecutionContext.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassNetworkIDFragmentInitializer)

UMassNetworkIDFragmentInitializer::UMassNetworkIDFragmentInitializer()
	: EntityQuery(*this)
{
	// Standalone + Server only. Clients receive NetIDs from the wire and the client-side
	// replication paths write them into the fragment directly.
	ExecutionFlags = (int32)(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ObservedTypes.Add(FMassNetworkIDFragment::StaticStruct());
	ObservedOperations = EMassObservedOperationFlags::Add;
}

void UMassNetworkIDFragmentInitializer::ConfigureQueries(const TSharedRef<FMassEntityManager>& /*EntityManager*/)
{
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadWrite);
}

void UMassNetworkIDFragmentInitializer::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
#if WITH_SERVER_CODE
	QUICK_SCOPE_CYCLE_COUNTER(MassProcessor_InitNetworkID_Run);

	// ExecutionFlags gates this to Standalone + Server, so reaching here on NM_Client would
	// indicate a Mass framework bug.
	const UWorld* World = EntityManager.GetWorld();
	check(!World || World->GetNetMode() != NM_Client);

	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
		{
			const TArrayView<FMassNetworkIDFragment> NetworkIDList = Context.GetMutableFragmentView<FMassNetworkIDFragment>();
			for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				NetworkIDList[EntityIt].NetID = UMassNetworkSubsystem::GetNextAvailableMassNetID();
			}
		});
#endif // WITH_SERVER_CODE
}
