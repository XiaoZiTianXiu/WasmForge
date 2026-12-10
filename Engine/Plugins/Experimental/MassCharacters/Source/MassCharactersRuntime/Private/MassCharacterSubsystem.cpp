// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterSubsystem.h"

#include "Animation/Skeleton.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "Iris/ReplicationSystem/ReplicationSystemDelegates.h"
#include "MassActorSubsystem.h"
#include "MassAgentComponent.h"
#include "MassCharacterBubble.h"
#include "MassCharacterCVarRegistry.h"
#include "MassCharacterGridFilter.h"
#include "MassCharacterSettings.h"
#include "MassCharacterVisualizationHandler.h"
#include "MassEntityConfigAsset.h"
#include "MassReplicationSubsystem.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "MassSimulationSubsystem.h"
#include "Net/Iris/ReplicationSystem/EngineReplicationBridge.h"
#include "Net/Iris/ReplicationSystem/ReplicationSystemUtil.h"

DEFINE_LOG_CATEGORY(LogMassCharacters);

const TArray<UMassCharacterSubsystem::FPawnReplicationUpdateInfo>& UMassCharacterSubsystem::GetPendingPawnReplicationUpdateInfos()
{
	return PendingPawnReplicationUpdateInfos;
}

void UMassCharacterSubsystem::ClearPendingPawnReplicationUpdateInfos()
{
	PendingPawnReplicationUpdateInfos.Reset();
}

void UMassCharacterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UWorld* World = GetWorld();
	check(World);
	EntityManager = UE::Mass::Utils::GetEntityManagerChecked(*World).AsShared();
	
	SpawnerSystem = Collection.InitializeDependency<UMassSpawnerSubsystem>();
	SimulationSystem = Collection.InitializeDependency<UMassSimulationSubsystem>();
	
	SimulationSystem->GetOnProcessingPhaseStarted(EMassProcessingPhase::PrePhysics)
		.AddUObject(this, &ThisClass::OnProcessingPhaseStarted, EMassProcessingPhase::PrePhysics);
	
	HandleLateCreation();
	
	OverrideSubsystemTraits<UMassCharacterSubsystem>(Collection);
}

void UMassCharacterSubsystem::PostInitialize()
{
	Super::PostInitialize();

	UWorld* World = GetWorld();
	UMassReplicationSubsystem* ReplicationSubsystem = UWorld::GetSubsystem<UMassReplicationSubsystem>(World);

	check(ReplicationSubsystem);
	ReplicationSubsystem->RegisterBubbleInfoClass(AMassCharacterClientBubbleInfo::StaticClass());

	for (const TSoftObjectPtr<UMassEntityConfigAsset>& CharacterEntityConfig : GetDefault<UMassCharacterSettings>()->CharacterEntityConfigsToRegister)
	{
		if (UMassEntityConfigAsset* ResolvedEntityConfig = CharacterEntityConfig.LoadSynchronous())
		{
			// GetOrCreateEntityTemplate actually registers our template ID which is needed for replication to work.
			// Unused variable with return value is here to suppress IDE warnings about unused return value.
			const FMassEntityTemplate& EntityTemplate = ResolvedEntityConfig->GetOrCreateEntityTemplate(*World);
		}
	}

}

void UMassCharacterSubsystem::Deinitialize()
{
	UnsubscribeFromReplicationSystem();
	// The flag is meaningless past teardown, no processor will consume it.
	bFullResetPending = false;

	ClientConfigs.Reset();
	PendingReplicationInit.Reset();

	Super::Deinitialize();
}

FMassEntityTemplateID UMassCharacterSubsystem::RegisterCharacterComponent(UMassCharacterComponent* CharacterComponent)
{
	AActor* AgentActor = CharacterComponent->GetOwner();
	check(AgentActor);
	UWorld* World = AgentActor->GetWorld();
	check(World);

	if (World->GetNetMode() >= NM_Client)
	{
		// We only register character entities in the server.
		return FMassEntityTemplateID();
	}

	TObjectPtr<const UMassEntityConfigAsset> EntityConfigAsset = CharacterComponent->EntityConfigAsset;
	if (!EntityConfigAsset)
	{
		UE_LOG(LogMassCharacters, Error, TEXT("Invalid Entity Config Asset for component [%s]"), *GetNameSafe(CharacterComponent));
		return FMassEntityTemplateID();
	}

	const FMassEntityConfig& EntityConfig = EntityConfigAsset->GetConfig();
	const FMassEntityTemplate& EntityTemplate = EntityConfig.GetOrCreateEntityTemplate(*World);
	
	TArray<UMassCharacterComponent*>& AgentQueue = PendingCharacterEntities.FindOrAdd(EntityTemplate.GetTemplateID());
	
	check(AgentQueue.Find(CharacterComponent) == INDEX_NONE);
	AgentQueue.Add(CharacterComponent);

	CharacterComponent->SetPendingEntityCreation();

	return EntityTemplate.GetTemplateID();
}

void UMassCharacterSubsystem::UnregisterCharacterComponent(UMassCharacterComponent* CharacterComponent)
{
	if (CharacterComponent->GetEntityHandle().IsValid())
	{
		// the entity has already been created. Destroy!
		const FMassEntityTemplate* EntityTemplate = nullptr;
		AActor* AgentActor = CharacterComponent->GetOwner();
		UWorld* World = AgentActor ? AgentActor->GetWorld() : nullptr;
		if (ensure(World) && CharacterComponent->EntityConfigAsset)
		{
			const FMassEntityConfig& EntityConfig = CharacterComponent->EntityConfigAsset->GetConfig();
			EntityTemplate = &EntityConfig.GetEntityTemplateChecked(*World);
		}

		FMassEntityHandle Entity = CharacterComponent->GetEntityHandle();
		// Clearing the entity before it become invalid as the clear contains notifications
		CharacterComponent->ClearEntityHandle();

		// Destroy the entity
		if (EntityManager->RequiresDeferredCommands())
		{
			// need to request via command buffer since we can't move entities while processing is happening
			EntityManager->Defer().DestroyEntity(Entity);
		}
		else if (ensure(EntityTemplate))
		{
			SpawnerSystem->DestroyEntities(TArrayView<FMassEntityHandle>(&Entity, 1));
		}
	}
	else if (CharacterComponent->GetCurrentState() == UMassCharacterComponent::EEntityState::EntityPendingCreation)
	{
		// hasn't been registered yet. Just remove it from the queue
		TArray<UMassCharacterComponent*>* AgentQueuePtr = PendingCharacterEntities.Find(CharacterComponent->GetTemplateID());
		if (ensureMsgf(AgentQueuePtr, TEXT("Trying to remove an agent component from initialization queue but there is no queue")))
		{
			ensureMsgf(AgentQueuePtr->Remove(CharacterComponent), TEXT("Trying to remove an agent component from initialization queue it's missing from the queue"));
		}
		
		CharacterComponent->EntityCreationAborted();
	}
}

void UMassCharacterSubsystem::NotifyCharacterComponentReplicated(UMassCharacterComponent* CharacterComponent)
{
	ReplicatedPawns.Add(CharacterComponent->GetNetID(), CharacterComponent);
}

void UMassCharacterSubsystem::NotifyCharacterComponentDestroyed(const UMassCharacterComponent* CharacterComponent)
{
	ReplicatedPawns.Remove(CharacterComponent->GetNetID());
}

void UMassCharacterSubsystem::SetLocalVisualizationDisabledForEntity(FMassNetworkID EntityNetID, bool bDisabled)
{
	if (!EntityNetID.IsValid())
	{
		return;
	}

	if (bDisabled)
	{
		LocallyDisabledVisualizations.Add(EntityNetID);
	}
	else
	{
		LocallyDisabledVisualizations.Remove(EntityNetID);
	}
}

bool UMassCharacterSubsystem::IsLocalVisualizationDisabledForEntity(FMassNetworkID EntityNetID) const
{
	return LocallyDisabledVisualizations.Contains(EntityNetID);
}

bool UMassCharacterSubsystem::IsPawnLocallySpawnedForEntity(FMassNetworkID EntityNetID) const
{
	QUICK_SCOPE_CYCLE_COUNTER(IsPawnLocallySpawnedForEntity)

	const TWeakObjectPtr<UMassCharacterComponent>* ComponentPtr = ReplicatedPawns.Find(EntityNetID);
	return ComponentPtr && ComponentPtr->IsValid();
}

bool UMassCharacterSubsystem::IsPawnVisualizationReadyForEntity(FMassNetworkID EntityNetID) const
{
	if (!IsPawnLocallySpawnedForEntity(EntityNetID))
	{
		return false;
	}

	TWeakObjectPtr<UMassCharacterComponent> CharacterComponent = ReplicatedPawns.FindChecked(EntityNetID);
	if (!CharacterComponent->UpdateCosmeticsReadyState()) 
	{
		return false;
	}

	return true;
}

void UMassCharacterSubsystem::SetPawnVisualizationEnabledForEntity(FMassNetworkID EntityNetID, bool bVisible)
{
	if (!IsPawnVisualizationReadyForEntity(EntityNetID))
	{
		return;
	}

	TWeakObjectPtr<UMassCharacterComponent> CharacterComponent = ReplicatedPawns.FindChecked(EntityNetID);
	CharacterComponent->SetSkeletalMeshVisibility(bVisible ?
		EMassCharacterSkeletalMeshVisibility::Visible :
		EMassCharacterSkeletalMeshVisibility::Hidden);
}

FTransform UMassCharacterSubsystem::GetSpawnedPawnTransformForEntity(FMassNetworkID EntityNetID) const
{
	QUICK_SCOPE_CYCLE_COUNTER(GetSpawnedPawnTransformForEntity)
	
	if (!IsPawnLocallySpawnedForEntity(EntityNetID))
	{
		return FTransform::Identity;
	}

	TWeakObjectPtr<UMassCharacterComponent> CharacterComponent = ReplicatedPawns.FindChecked(EntityNetID);
	if (ACharacter* CharacterOwner = CharacterComponent->GetOwner<ACharacter>())
	{
		QUICK_SCOPE_CYCLE_COUNTER(FixHeight)
		
		FTransform ActorTransform;
		
		float HalfHeight = CharacterOwner->GetRootComponent()->Bounds.BoxExtent.Z;
		ActorTransform = CharacterOwner->GetTransform();
		ActorTransform.AddToTranslation(FVector(0, 0, -HalfHeight));
		
		return ActorTransform;
	}

	if (CharacterComponent->GetOwner())
	{
		return CharacterComponent->GetOwner()->GetTransform();
	}

	return FTransform::Identity;
}

bool UMassCharacterSubsystem::IsPawnVisualizationEnabledForEntity(FMassNetworkID EntityNetID) const
{
	if (!IsPawnLocallySpawnedForEntity(EntityNetID))
	{
		return false;
	}
	TWeakObjectPtr<UMassCharacterComponent> CharacterComponent = ReplicatedPawns.FindChecked(EntityNetID);
	return CharacterComponent->IsSkeletalMeshVisible();
}

ACharacter* UMassCharacterSubsystem::GetPawnForEntity(FMassNetworkID EntityNetID) const
{
	TWeakObjectPtr<UMassCharacterComponent> ReplicatedComponent = ReplicatedPawns.FindRef(EntityNetID);
	if (!ReplicatedComponent.IsValid())
	{
		return nullptr;
	}

	AActor* Owner = ReplicatedComponent->GetOwner();
	return IsValid(Owner) ? Cast<ACharacter>(Owner) : nullptr;
}

bool UMassCharacterSubsystem::UpdatePawnVisualizationStatus(FMassNetworkID EntityNetID, ACharacter*& OutPawn)
{
	OutPawn = nullptr;

	const TWeakObjectPtr<UMassCharacterComponent>* ComponentPtr = ReplicatedPawns.Find(EntityNetID);
	if (!ComponentPtr || !ComponentPtr->IsValid())
	{
		return false;
	}

	UMassCharacterComponent* CharacterComponent = ComponentPtr->Get();
	const bool bReady = CharacterComponent->UpdateCosmeticsReadyState();

	CharacterComponent->SetSkeletalMeshVisibility(bReady ?
		EMassCharacterSkeletalMeshVisibility::Visible :
		EMassCharacterSkeletalMeshVisibility::Hidden);

	if (!bReady)
	{
		return false;
	}

	AActor* Owner = CharacterComponent->GetOwner();
	OutPawn = IsValid(Owner) ? Cast<ACharacter>(Owner) : nullptr;
	return OutPawn != nullptr;
}

void UMassCharacterSubsystem::OnProcessingPhaseStarted(const float DeltaSeconds, const EMassProcessingPhase Phase)
{
	switch (Phase)
	{
	case EMassProcessingPhase::PrePhysics:
		SyncReplicationSystemSubscription();

		// initialize what needs initialization
		if (PendingCharacterEntities.Num() > 0)
		{
			HandlePendingInitialization();
		}
		break;
	default:
		// unhandled phases, by design, not every phase needs to be handled by the Actor subsystem
		break;
	}
}

void UMassCharacterSubsystem::SyncReplicationSystemSubscription()
{
	// SubscribedReplicationSystem.Get() returns nullptr immediately after destruction: DestroyReplicationSystem
	// calls MarkAsGarbage synchronously on GT, and TWeakObjectPtr also catches slot reuse via the serial bump.
	UReplicationSystem* CurrentRepSystem = UE::Net::FReplicationSystemUtil::GetReplicationSystem(GetWorld());
	UReplicationSystem* CachedRepSystem = SubscribedReplicationSystem.Get();

	// Invariant: cached pointer and delegate handle move together via Subscribe/Unsubscribe.
	checkSlow(CachedRepSystem == nullptr || ConnectionRemovedHandle.IsValid());

	// Already subscribed to the active ReplicationSystem (common case).
	if (CurrentRepSystem != nullptr && CurrentRepSystem == CachedRepSystem && ConnectionRemovedHandle.IsValid())
	{
		return;
	}

	// Our subscription (if any) is no longer valid against CurrentRepSystem.
	// OR is required: after destroy, CachedRepSystem is null but the handle remains valid.
	if (ConnectionRemovedHandle.IsValid() || CachedRepSystem != nullptr)
	{
		UnsubscribeFromReplicationSystem();
	}

	if (CurrentRepSystem != nullptr)
	{
		SubscribeToReplicationSystem(CurrentRepSystem);
	}
}

void UMassCharacterSubsystem::UnsubscribeFromReplicationSystem()
{
	if (UReplicationSystem* CachedRepSystem = SubscribedReplicationSystem.Get())
	{
		if (ConnectionRemovedHandle.IsValid())
		{
			CachedRepSystem->GetDelegates().OnConnectionRemoved().Remove(ConnectionRemovedHandle);
		}
	}
	ConnectionRemovedHandle.Reset();
	SubscribedReplicationSystem = nullptr;

	// Drop queued state that referenced the old system. Per-entity cleanup is deferred to the
	// processor via bFullResetPending because it requires entity iteration.
	PendingPawnReplicationUpdateInfos.Reset();
	PendingConnectionRemovals.Reset();
	bFullResetPending = true;
}

void UMassCharacterSubsystem::SubscribeToReplicationSystem(UReplicationSystem* RepSystem)
{
	ConnectionRemovedHandle = RepSystem->GetDelegates().OnConnectionRemoved().AddUObject(
		this, &UMassCharacterSubsystem::HandleIrisConnectionRemoved);
	SubscribedReplicationSystem = RepSystem;
}

void UMassCharacterSubsystem::HandleIrisConnectionRemoved(UE::Net::FConnectionHandle ConnectionHandle)
{
	checkf(IsInGameThread(), TEXT("UMassCharacterSubsystem does not support OnConnectionRemoved being fired off the game thread."));

	// No lock on the queues mutated below: the consuming processor is GT-pinned.

	// Per ReplicationSystemDelegates.h, OnConnectionRemoved is parent-only today; guard against future child broadcasts.
	if (!ConnectionHandle.IsParentConnection())
	{
		return;
	}

	const uint32 ConnectionId = ConnectionHandle.GetParentConnectionId();

	// Strip queued replication updates synchronously so the next Iris Filter pass cannot apply them
	// to a fresh connection that recycles the same slot.
	PendingPawnReplicationUpdateInfos.RemoveAll(
		[ConnectionId](const FPawnReplicationUpdateInfo& Info)
		{
			return Info.ConnectionId == ConnectionId;
		});

	// Queue per-entity PawnSpawnTime / OwningConnectionId cleanup for the next processor tick.
	PendingConnectionRemovals.Add(ConnectionId);
}

void UMassCharacterSubsystem::RegisterForIrisFilter(const UMassCharacterComponent* Component, UReplicationSystem* ReplicationSystem) const
{
	if (!Component)
	{
		UE_LOG(LogMassCharacters, Warning, TEXT("RegisterForIrisFilter: Null Component"));
		return;
	}
	
	check(ReplicationSystem);
	const UEngineReplicationBridge* Bridge = Cast<UEngineReplicationBridge>(ReplicationSystem->GetReplicationBridge());
	if (Bridge != nullptr)
	{
		const AActor* Owner = Component->GetOwner();
		const UE::Net::FNetRefHandle ReplicatedHandle = Bridge->GetReplicatedRefHandle(Owner);
		if (ReplicatedHandle.IsValid())
		{
			const UE::Net::FNetObjectFilterHandle CharacterFilterHandle = ReplicationSystem->GetFilterHandle(UMassCharacterGridFilter::Name);
			if (ensure(CharacterFilterHandle != UE::Net::InvalidNetObjectFilterHandle))
			{
				ReplicationSystem->SetFilter(ReplicatedHandle, CharacterFilterHandle);
			}
		}
		else
		{
			UE_LOG(LogMassCharacters, Warning, TEXT("RegisterForIrisFilter: ReplicationHandle Invalid (%s)"), *GetNameSafe(Owner));
		}
	}
	else
	{
		UE_LOG(LogMassCharacters, Warning, TEXT("RegisterForIrisFilter: Failed to find Bridge"));
	}
}

void UMassCharacterSubsystem::HandlePendingInitialization()
{
	check(EntityManager);
	check(SpawnerSystem);
	check(SimulationSystem);
	check(SimulationSystem->IsDuringMassProcessing() == false);
	
	for (TPair<FMassEntityTemplateID, TArray<UMassCharacterComponent*>> EntitiesPerTemplateID : PendingCharacterEntities)
	{
		const FMassEntityTemplateID EntityTemplateID = EntitiesPerTemplateID.Key;
		const TSharedRef<FMassEntityTemplate>* EntityTemplatePtr = SpawnerSystem->GetTemplateRegistryInstance().FindTemplateFromTemplateID(EntityTemplateID);
		check(EntityTemplatePtr);
		const FMassEntityTemplate& EntityTemplate = EntityTemplatePtr->Get();
	
		TArray<UMassCharacterComponent*>& CharacterComponents = EntitiesPerTemplateID.Value;
		const int32 NewEntityCount = CharacterComponents.Num();
	
		if (NewEntityCount <= 0)
		{
			// this case is perfectly fine, all agents registered and unregistered before we processed the queue
			continue;
		}
	
		TArray<FMassEntityHandle> Entities;
		{
			TSharedPtr<FMassEntityManager::FEntityCreationContext> CreationContext =
				SpawnerSystem->SpawnEntities(EntityTemplate, NewEntityCount, Entities);
			check(Entities.Num() == NewEntityCount);
			
			if (EntityTemplate.GetObjectFragmentInitializers().Num())
			{
				const TConstArrayView<FMassEntityTemplateData::FObjectFragmentInitializerFunction> ObjectFragmentInitializers = EntityTemplate.GetObjectFragmentInitializers();

				for (int CharacterIndex = 0; CharacterIndex < Entities.Num(); ++CharacterIndex)
				{
					FMassEntityView EntityView(EntityTemplate.GetArchetype(), Entities[CharacterIndex]);
				
					AActor* Owner = CharacterComponents[CharacterIndex]->GetOwner();
					check(Owner);
					for (const FMassEntityTemplateData::FObjectFragmentInitializerFunction& Initializer : ObjectFragmentInitializers)
					{
						Initializer(*Owner, EntityView, EMassTranslationDirection::ActorToMass);
					}
				}
			}
			
			// Initialize fragment data
			for (int AgentIndex = 0; AgentIndex < Entities.Num(); ++AgentIndex)
			{
				AActor* Owner = CharacterComponents[AgentIndex]->GetOwner();
				
				// Set the MassActorFragment for use by Server Animation Selection, will use the ActorFragment to get the actor for animation data
				FMassActorFragment* ActorFragmentDataPtr = EntityManager->GetFragmentDataPtr<FMassActorFragment>(Entities[AgentIndex]);
				if (ActorFragmentDataPtr)
				{
					ActorFragmentDataPtr->SetAndUpdateHandleMap(Entities[AgentIndex], Owner, /*bInIsOwnedByMass=*/false);
				}

				FMassCharacterInstancedVisualizationParameters* VisualizationParameters = EntityManager->GetConstSharedFragmentDataPtr<FMassCharacterInstancedVisualizationParameters>(Entities[AgentIndex]);
				FMassCharacterVisualizationFragment* VisualizationFragment = EntityManager->GetFragmentDataPtr<FMassCharacterVisualizationFragment>(Entities[AgentIndex]);
				
				// Set the Visualization Key here, this Visualization Data will replicate to Clients for Determining MassRepresentation Info
				if (VisualizationFragment && VisualizationParameters && VisualizationParameters->VisualizationLookupObject.IsValid())
				{
					VisualizationFragment->VisualizationData = VisualizationParameters->VisualizationLookupObject->GetVisualizationDataForActor(Owner);
				}
			}
		}
		
		// Call this outside the CreationContext to make sure NetID is properly set in the NetworkIDFragment before we read it
		for (int AgentIndex = 0; AgentIndex < Entities.Num(); ++AgentIndex)
		{
			CharacterComponents[AgentIndex]->SetEntityHandle(Entities[AgentIndex]);
		}
	}

	PendingCharacterEntities.Reset();
}

void UMassCharacterSubsystem::SetPawnReplicatedToConnection(UE::Net::FNetRefHandle NetRefHandle, uint32 ConnectionId, bool bShouldReplicate)
{
	FPawnReplicationUpdateInfo& NewReplicationUpdateInfo = PendingPawnReplicationUpdateInfos.Emplace_GetRef();
	NewReplicationUpdateInfo.NetRefHandle = NetRefHandle;
	NewReplicationUpdateInfo.ConnectionId = ConnectionId;
	NewReplicationUpdateInfo.bShouldReplicate = bShouldReplicate;
}

const TSet<uint32>& UMassCharacterSubsystem::GetPendingConnectionRemovals() const
{
	return PendingConnectionRemovals;
}

void UMassCharacterSubsystem::ClearPendingConnectionRemovals()
{
	PendingConnectionRemovals.Reset();
}

bool UMassCharacterSubsystem::IsFullResetPending() const
{
	return bFullResetPending;
}

void UMassCharacterSubsystem::ClearFullResetPending()
{
	bFullResetPending = false;
}

bool UMassCharacterSubsystem::MakeSkinnedMeshVisualizationDescFromDataAsset(const UMassCharacterISKMDataAsset* InDataAsset, FSkinnedMeshInstanceVisualizationDesc& OutDesc)
{
	if (!IsValid(InDataAsset))
	{
		UE_LOGF(LogMassCharacters, Warning, "MakeSkinnedMeshVisualizationDescFromDataAsset: Invalid data asset provided");
		return false;
	}

	if (InDataAsset->GetSkinnedAsset() == nullptr)
	{
		UE_LOGF(LogMassCharacters, Warning, "MakeSkinnedMeshVisualizationDescFromDataAsset: Invalid Skinned Asset in %ls", *GetNameSafe(InDataAsset));
		return false;
	}

	FMassSkinnedMeshInstanceVisualizationMeshDesc MeshDescription;
	MeshDescription.bCastShadows = true;
	MeshDescription.Asset = InDataAsset->GetSkinnedAsset();
	MeshDescription.TransformProvider = InDataAsset->GetTransformProvider();

	OutDesc.Meshes.Add(MeshDescription);
	OutDesc.TransformOffset = InDataAsset->GetLocalVisualizationTransform();
	OutDesc.bUseTransformOffset = true;

	return true;
}

void UMassCharacterSubsystem::SetClientConfig(APlayerController* PC, FName CVarPrefix, const FMassCharacterClientConfig& Config)
{
	if (PC == nullptr)
	{
		return;
	}

	FMassCharacterClientConfigBindings Bindings;
	if (!FMassCharacterCVarRegistry::TryGetBindings(CVarPrefix, Bindings))
	{
		// No bindings registered for this prefix means a malicious or stale client. Drop the entry.
		UE_LOGF(LogMassCharacters, Warning, "SetClientConfig from %ls: prefix '%ls' is not registered; dropping payload.",
			*GetNameSafe(PC), *CVarPrefix.ToString());
		return;
	}

	FMassCharacterClientConfig Clamped = Config;
	FMassCharacterCVarRegistry::ClampToBindings(CVarPrefix, Clamped);

	const TWeakObjectPtr<APlayerController> Key(PC);

	// Opportunistic prune of GC'd PC entries. Runs on the write path (cvar-change frequency) instead
	// of every tick so the cost amortizes against actual writes rather than the processor cadence.
	for (auto It = ClientConfigs.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = PendingReplicationInit.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	// OFF->ON edge on bOptedIn arms the pending-replication-init flush.
	bool bPreviousOptedIn = false;
	if (TMap<FName, FMassCharacterClientConfig>* InnerMap = ClientConfigs.Find(Key))
	{
		if (FMassCharacterClientConfig* ExistingPrefixConfig = InnerMap->Find(CVarPrefix))
		{
			bPreviousOptedIn = ExistingPrefixConfig->bOptedIn;
		}
	}

	if (!bPreviousOptedIn && Clamped.bOptedIn)
	{
		PendingReplicationInit.FindOrAdd(Key).Add(CVarPrefix);
	}

	ClientConfigs.FindOrAdd(Key).FindOrAdd(CVarPrefix) = Clamped;
}

bool UMassCharacterSubsystem::TryGetClientConfig(const APlayerController* PC, FName CVarPrefix, FMassCharacterClientConfig& OutConfig) const
{
	if (PC == nullptr)
	{
		return false;
	}
	const TWeakObjectPtr<APlayerController> Key(const_cast<APlayerController*>(PC));
	const TMap<FName, FMassCharacterClientConfig>* InnerMap = ClientConfigs.Find(Key);
	if (InnerMap == nullptr)
	{
		return false;
	}
	const FMassCharacterClientConfig* Found = InnerMap->Find(CVarPrefix);
	if (Found == nullptr)
	{
		return false;
	}
	OutConfig = *Found;
	return true;
}

bool UMassCharacterSubsystem::ConsumePendingReplicationInit(APlayerController* PC, FName CVarPrefix)
{
	if (PC == nullptr)
	{
		return false;
	}
	const TWeakObjectPtr<APlayerController> Key(PC);
	TSet<FName>* Prefixes = PendingReplicationInit.Find(Key);
	if (Prefixes == nullptr)
	{
		return false;
	}
	const bool bWasPending = Prefixes->Remove(CVarPrefix) > 0;
	if (Prefixes->IsEmpty())
	{
		PendingReplicationInit.Remove(Key);
	}
	return bWasPending;
}


