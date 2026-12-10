// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MassCharacterComponent.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "MassCharacterFragments.h"
#include "MassCharacterPawnConfigRegistry.h"
#include "MassCharacterSubsystem.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassReplicationFragments.h"
#include "MassReplicationTypes.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Net/Iris/ReplicationSystem/EngineReplicationBridge.h"
#include "Net/Iris/ReplicationSystem/ReplicationSystemUtil.h"
#include "Net/UnrealNetwork.h"

UMassCharacterComponent::UMassCharacterComponent()
{
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);
}

void UMassCharacterComponent::SetEntityHandle(const FMassEntityHandle NewHandle)
{
	CharacterEntityHandle = NewHandle;
	CurrentEntityState = EEntityState::EntityCreated;

#if UE_REPLICATION_COMPILE_SERVER_CODE
	if (IsNetSimulating())
	{
		return;
	}
	
	if (const UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(GetWorld()))
	{
		const FMassEntityManager& EntityManager = EntitySubsystem->GetEntityManager();
		
		// Fetch NetID if it exists
		if (const FMassNetworkIDFragment* NetIDFragment = EntityManager.GetFragmentDataPtr<FMassNetworkIDFragment>(CharacterEntityHandle))
		{
			NetID = NetIDFragment->NetID;
			MARK_PROPERTY_DIRTY_FROM_NAME(UMassCharacterComponent, NetID, this);
		}
	}
	
	// Setup Fragment with network information
	SetupPawnReplicationFilterFragment();
#endif // UE_REPLICATION_COMPILE_SERVER_CODE
}

const FMassEntityHandle& UMassCharacterComponent::GetEntityHandle() const
{
	return CharacterEntityHandle;
}

void UMassCharacterComponent::ClearEntityHandle()
{
	CharacterEntityHandle = FMassEntityManager::InvalidEntity;
	CurrentEntityState = EEntityState::None;
}

UMassCharacterComponent::EEntityState UMassCharacterComponent::GetCurrentState() const
{
	return CurrentEntityState;
}

void UMassCharacterComponent::SetPendingEntityCreation()
{
	CurrentEntityState = EEntityState::EntityPendingCreation;
}

void UMassCharacterComponent::EntityCreationAborted()
{
	CurrentEntityState = EEntityState::None;
}

FMassEntityTemplateID UMassCharacterComponent::GetTemplateID() const
{
	return TemplateID;
}

FMassNetworkID UMassCharacterComponent::GetNetID() const
{
	return NetID;
}

bool UMassCharacterComponent::UpdateCosmeticsReadyState()
{
	if (CurrentCosmeticsState <= EMassCharacterCosmeticsState::Loading)
	{
		return false;
	}
	if (CurrentCosmeticsState >= EMassCharacterCosmeticsState::Ready)
	{
		return true;
	}

	// If we got here, then CurrentCosmeticsState == EMassCharacterCosmeticsState::Waiting
	
	// Wait a few frames for SKM stabilization
	constexpr uint32 FrameCountDelayForCosmetics = 5;
	if (GFrameCounter - FrameCosmeticsInitialized > FrameCountDelayForCosmetics)
	{
		CurrentCosmeticsState = EMassCharacterCosmeticsState::Ready;
		return true;
	}
	return false;
}

void UMassCharacterComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
	
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	UWorld* World = GetWorld();
	if (World && World->bIsTearingDown)
	{
		// no need to Unregister during world teardown
		return;
	}
	
	if (UMassCharacterSubsystem* CharacterSubsystem = UWorld::GetSubsystem<UMassCharacterSubsystem>(World))
	{
		CharacterSubsystem->NotifyCharacterComponentDestroyed(this);
	}
#endif // UE_REPLICATION_COMPILE_CLIENT_CODE
}

void UMassCharacterComponent::OnRegister()
{
	Super::OnRegister();

	if (IsNetSimulating())
	{
		if (NetID.IsValid())
		{
			// Make sure we register the replicated component if we already have a valid NetID
			OnRep_NetID();
			return;
		}
	}

	if (IsRunningCommandlet() || IsRunningCookCommandlet() || UE::GetIsCookerLoadingPackage())
	{
		// ignore, we're not doing any registration while cooking or running a commandlet
		return;
	}

	if (GetOuter() == nullptr || GetOuter()->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || HasAnyFlags(RF_ArchetypeObject))
	{
		return;
	}

	UWorld* World = GetWorld();
	if (World == nullptr || World->WorldType == EWorldType::None || World->WorldType == EWorldType::Inactive
#if WITH_EDITOR
		|| World->IsPreviewWorld() || World->IsGameWorld() == false
#endif // WITH_EDITOR
		)
	{
		// we don't care about preview worlds. Those are transient, temporary worlds like the one created when opening a BP editor.
		return;
	}

	// Authored CDO state wins; otherwise resolve via the pawn-class registry (the path used when the
	// component is injected at runtime instead of being baked into a BP class).
	if (EntityConfigAsset == nullptr)
	{
		if (AActor* Owner = GetOwner())
		{
			EntityConfigAsset = FMassCharacterPawnConfigRegistry::FindForPawnClass(Owner->GetClass());
		}
	}

	UMassCharacterSubsystem* CharacterSubsystem = UWorld::GetSubsystem<UMassCharacterSubsystem>(GetWorld());
	if (ensureMsgf(CharacterSubsystem, TEXT("Unable to find UMassCharacterSubsystem instance. Make sure the world is initialized")))
	{
		TemplateID = CharacterSubsystem->RegisterCharacterComponent(this);
	}
}

void UMassCharacterComponent::OnUnregister()
{
	Super::OnUnregister();

	UWorld* World = GetWorld();
	if (World && World->bIsTearingDown)
	{
		// no need to Unregister during world teardown
		return;
	}

	if (UMassCharacterSubsystem* CharacterSubsystem = UWorld::GetSubsystem<UMassCharacterSubsystem>(World))
	{
		CharacterSubsystem->UnregisterCharacterComponent(this);
	}
}

void UMassCharacterComponent::OnReplicationStartedForIris(const FOnReplicationStartedParams& OnReplicationStartedParams)
{
	Super::OnReplicationStartedForIris(OnReplicationStartedParams);
	
#if UE_REPLICATION_COMPILE_SERVER_CODE
	if (const UMassCharacterSubsystem* CharacterSubsystem = UWorld::GetSubsystem<UMassCharacterSubsystem>(GetWorld()))
	{
		UReplicationSystem* ReplicationSystem = UE::Net::FReplicationSystemUtil::GetReplicationSystem(GetOwner());
		check(ReplicationSystem != nullptr);
		CharacterSubsystem->RegisterForIrisFilter(this, ReplicationSystem);
	}
	
	SetupPawnReplicationFilterFragment();
#endif
}

void UMassCharacterComponent::OnStopReplicationForIris(const FOnStopReplicationParams& OnStopReplicationParams)
{
	InvalidateReplicationFilterFragment();
	
	Super::OnStopReplicationForIris(OnStopReplicationParams);
}

void UMassCharacterComponent::SetupPawnReplicationFilterFragment() const
{
	if (!CharacterEntityHandle.IsValid())
	{
		return;
	}
	
	if (const UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(GetWorld()))
	{
		const FMassEntityManager& EntityManager = EntitySubsystem->GetEntityManager();
		if (FMassCharacterPawnReplicationFilterFragment* ReplicationFilterFragment = EntityManager.GetFragmentDataPtr<FMassCharacterPawnReplicationFilterFragment>(CharacterEntityHandle))
		{
			if (const UReplicationSystem* ReplicationSystem = UE::Net::FReplicationSystemUtil::GetReplicationSystem(GetOwner()))
			{
				if (const UEngineReplicationBridge* Bridge = Cast<UEngineReplicationBridge>(ReplicationSystem->GetReplicationBridge()))
				{
					const UE::Net::FNetRefHandle ReplicatedHandle = Bridge->GetReplicatedRefHandle(GetOwner());
					if (ReplicatedHandle.IsValid())
					{
						ReplicationFilterFragment->NetRefHandle = ReplicatedHandle;
						ReplicationFilterFragment->OwningConnectionId = ReplicationSystem->GetOwningNetConnection(ReplicationFilterFragment->NetRefHandle);
						ReplicationFilterFragment->PawnSpawnTime.Reset();

						if (const ACharacter* OwnerCharacter = Cast<ACharacter>(GetOwner()))
						{
							if (const UCapsuleComponent* Capsule = OwnerCharacter->GetCapsuleComponent())
							{
								ReplicationFilterFragment->CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
								ReplicationFilterFragment->CapsuleRadius = Capsule->GetScaledCapsuleRadius();
							}
						}
					}
				}
			}
		}
	}
}

void UMassCharacterComponent::InvalidateReplicationFilterFragment() const
{
	if (!CharacterEntityHandle.IsValid())
	{
		return;
	}
	
	if (const UMassEntitySubsystem* EntitySubsystem = UWorld::GetSubsystem<UMassEntitySubsystem>(GetWorld()))
	{
		const FMassEntityManager& EntityManager = EntitySubsystem->GetEntityManager();
		if (FMassCharacterPawnReplicationFilterFragment* ReplicationFilterFragment = EntityManager.GetFragmentDataPtr<FMassCharacterPawnReplicationFilterFragment>(CharacterEntityHandle))
		{
			ReplicationFilterFragment->NetRefHandle = UE::Net::FNetRefHandle();
			ReplicationFilterFragment->OwningConnectionId = 0;
			ReplicationFilterFragment->PawnSpawnTime.Reset();
		}
	}
}

void UMassCharacterComponent::OnRep_NetID()
{
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	if (UMassCharacterSubsystem* CharacterSubsystem = UWorld::GetSubsystem<UMassCharacterSubsystem>(GetWorld()))
	{
		CharacterSubsystem->NotifyCharacterComponentReplicated(this);
	}
#endif // UE_REPLICATION_COMPILE_CLIENT_CODE
}

void UMassCharacterComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams SharedParams;
	SharedParams.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(UMassCharacterComponent, NetID, SharedParams);
}

void UMassCharacterComponent::SetSkeletalMeshVisibility(EMassCharacterSkeletalMeshVisibility NewVisibility)
{
	// If we're not ready, do not try to make things visible
	if (NewVisibility == EMassCharacterSkeletalMeshVisibility::Visible && CurrentCosmeticsState < EMassCharacterCosmeticsState::Ready)
	{
		return;
	}

	bool bVisible = NewVisibility == EMassCharacterSkeletalMeshVisibility::Visible;
	bool bShouldTick = NewVisibility >= EMassCharacterSkeletalMeshVisibility::TickOnly;

	// Only mess with current state if we're already ready
	if (CurrentCosmeticsState >= EMassCharacterCosmeticsState::Ready)
	{
		EMassCharacterCosmeticsState NewCosmeticsState = NewVisibility == EMassCharacterSkeletalMeshVisibility::Visible ?
			EMassCharacterCosmeticsState::Visible : EMassCharacterCosmeticsState::Ready;
		if (NewCosmeticsState == CurrentCosmeticsState)
		{
			return;
		}
		CurrentCosmeticsState = NewCosmeticsState;
	}

	// Actually toggle the current visible state for all SKMs
	if (ACharacter* OwningPlayerPawn = Cast<ACharacter>(GetOwner()))
	{
		// We explicitly leave the original root mesh ticking to make sure root motion and such still work
		OwningPlayerPawn->GetMesh()->bNoSkeletonUpdate = !bShouldTick;
	
		TInlineComponentArray<USceneComponent*> ComponentStack;
		ComponentStack.Append(OwningPlayerPawn->GetMesh()->GetAttachChildren());

		while (ComponentStack.Num() > 0)
		{
			if (USceneComponent* const CurrentComp = ComponentStack.Pop(EAllowShrinking::No))
			{
				ComponentStack.Append(CurrentComp->GetAttachChildren());

				if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(CurrentComp))
				{
					SkeletalMeshComponent->bNoSkeletonUpdate = !bShouldTick;
					SkeletalMeshComponent->SetComponentTickEnabled(bShouldTick);
					SkeletalMeshComponent->SetReceivesDecals(bVisible);

					CurrentComp->SetVisibility(bVisible, false);
					CurrentComp->MarkRenderStateDirty();	
				}			
			}
		}
	}
}

bool UMassCharacterComponent::IsSkeletalMeshVisible() const
{
	return CurrentCosmeticsState == EMassCharacterCosmeticsState::Visible;
}
