// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameFeatureAction_MassCharactersSetup.h"

#include "Components/GameFrameworkComponentManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MassCharacterClientConfigComponent.h"
#include "MassCharacterComponent.h"
#include "MassCharacterCVarRegistry.h"
#include "MassCharacterPawnConfigRegistry.h"
#include "MassCharacterTraits.h"
#include "MassCharacterTypes.h"
#include "MassEntityConfigAsset.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "MassCharacters"

void UGameFeatureAction_MassCharactersSetup::OnGameFeatureActivating(FGameFeatureActivatingContext& Context)
{
	// Guards against double-activation (hot-reload, paused-then-resumed): TMap::Add would silently
	// drop the prior state, leaking its delegate handle and registry entry. Placed before the
	// resolve check so a failed re-activation still cleans up the prior successful one.
	if (ContextStates.Contains(Context))
	{
		ensureMsgf(false, TEXT("%s: double-activation for the same context; tearing down prior state."), *GetPathName());
		CleanupContext(Context);
	}

	// EntityConfigAsset must be loaded at activation: cvar-prefix registration needs to walk its
	// traits before any client connects, and the registry needs the resolved pointer. Other class
	// refs stay soft and load lazily in AddToWorld.
	UMassEntityConfigAsset* ResolvedEntityConfig = EntityConfigAsset.LoadSynchronous();
	if (ResolvedEntityConfig == nullptr || PawnClass.IsNull() || PlayerControllerClass.IsNull())
	{
		UE_LOGF(LogMassCharacters, Warning, "%ls activation skipped: missing required class/asset (PawnClass=%ls, EntityConfig=%ls, PCClass=%ls).",
			*GetPathName(), *PawnClass.ToString(), *EntityConfigAsset.ToString(), *PlayerControllerClass.ToString());
		return;
	}

	if (FMassCharacterCVarRegistry::RegisterPrefixesFromConfigAsset(ResolvedEntityConfig))
	{
		FMassCharacterCVarRegistry::ApplyINIOverridesFromMergedConfigs();
	}

	// State must exist before publishing to the registry: a failure between the two steps would
	// leave a stranded registry entry with no FContextState to drive its cleanup.
	FContextState& State = ContextStates.Add(Context);
	State.GameInstanceStartHandle = FWorldDelegates::OnStartGameInstance.AddUObject(
		this, &UGameFeatureAction_MassCharactersSetup::HandleGameInstanceStart, FGameFeatureStateChangeContext(Context));

	// Per-world entity-template registration. Required because OnStartGameInstance only fires once
	// per game instance, but pawns need the template registered against EACH map's template registry;
	// server-traveled maps and client-loaded maps within the same GI would otherwise be missed.
	State.PostLoadMapWithWorldHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
		this, &UGameFeatureAction_MassCharactersSetup::HandlePostLoadMapWithWorld, FGameFeatureStateChangeContext(Context));

	FMassCharacterPawnConfigRegistry::Register(PawnClass.ToSoftObjectPath(), ResolvedEntityConfig);

	for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
	{
		if (Context.ShouldApplyToWorldContext(WorldContext))
		{
			AddToWorld(WorldContext, State);
		}
	}
}

void UGameFeatureAction_MassCharactersSetup::OnGameFeatureDeactivating(FGameFeatureDeactivatingContext& Context)
{
	CleanupContext(Context);
}

void UGameFeatureAction_MassCharactersSetup::CleanupContext(const FGameFeatureStateChangeContext& Context)
{
	FContextState* State = ContextStates.Find(Context);
	if (State == nullptr)
	{
		return;
	}

	if (State->GameInstanceStartHandle.IsValid())
	{
		FWorldDelegates::OnStartGameInstance.Remove(State->GameInstanceStartHandle);
	}
	if (State->PostLoadMapWithWorldHandle.IsValid())
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(State->PostLoadMapWithWorldHandle);
	}

	// Releasing the last shared handle for a request makes UGameFrameworkComponentManager remove
	// the request and destroy already-injected component instances on existing actors.
	State->ComponentRequestHandles.Empty();

	FMassCharacterPawnConfigRegistry::Unregister(PawnClass.ToSoftObjectPath());

	ContextStates.Remove(Context);

	// CVars persist across activate/deactivate so user-applied values survive reactivation;
	// module unload tears them down. Entity templates die with their owning world.
}

void UGameFeatureAction_MassCharactersSetup::AddToWorld(const FWorldContext& WorldContext, FContextState& State)
{
	UWorld* World = WorldContext.World();
	UGameInstance* GameInstance = WorldContext.OwningGameInstance;

	if (GameInstance == nullptr || World == nullptr || !World->IsGameWorld())
	{
		return;
	}

	UGameFrameworkComponentManager* CompMgr = UGameInstance::GetSubsystem<UGameFrameworkComponentManager>(GameInstance);
	if (CompMgr == nullptr)
	{
		return;
	}

	// Component classes are loaded lazily: an activation that matches no world pays no load cost.
	UClass* ResolvedPawnComponentClass = PawnComponentClass.IsNull()
		? UMassCharacterComponent::StaticClass()
		: PawnComponentClass.LoadSynchronous();
	UClass* ResolvedClientConfigComponentClass = ClientConfigComponentClass.IsNull()
		? UMassCharacterClientConfigComponent::StaticClass()
		: ClientConfigComponentClass.LoadSynchronous();

	if (ResolvedPawnComponentClass == nullptr || ResolvedClientConfigComponentClass == nullptr)
	{
		return;
	}

	RegisterEntityTemplateForWorld(World, /*bDestroyExisting=*/false);

	State.ComponentRequestHandles.Add(CompMgr->AddComponentRequest(
		PawnClass, TSubclassOf<UActorComponent>(ResolvedPawnComponentClass)));

	State.ComponentRequestHandles.Add(CompMgr->AddComponentRequest(
		PlayerControllerClass, TSubclassOf<UActorComponent>(ResolvedClientConfigComponentClass)));
}

void UGameFeatureAction_MassCharactersSetup::RegisterEntityTemplateForWorld(UWorld* World, bool bDestroyExisting)
{
	UMassEntityConfigAsset* ResolvedEntityConfig = EntityConfigAsset.LoadSynchronous();
	if (World == nullptr || ResolvedEntityConfig == nullptr)
	{
		return;
	}

	// PostLoadMapWithWorld re-registers with destroy-first to recover from stale template handles
	// pointing at the previous world's template registry (server travel, client map load, PIE
	// shutdown/restart).
	if (bDestroyExisting)
	{
		ResolvedEntityConfig->DestroyEntityTemplate(*World);
	}
	(void)ResolvedEntityConfig->GetOrCreateEntityTemplate(*World);
}

void UGameFeatureAction_MassCharactersSetup::HandleGameInstanceStart(UGameInstance* GameInstance, FGameFeatureStateChangeContext ChangeContext)
{
	FWorldContext* WorldContext = GameInstance ? GameInstance->GetWorldContext() : nullptr;
	if (WorldContext == nullptr || !ChangeContext.ShouldApplyToWorldContext(*WorldContext))
	{
		return;
	}

	FContextState* State = ContextStates.Find(ChangeContext);
	if (State == nullptr)
	{
		return;
	}

	AddToWorld(*WorldContext, *State);
}

void UGameFeatureAction_MassCharactersSetup::HandlePostLoadMapWithWorld(UWorld* World, FGameFeatureStateChangeContext ChangeContext)
{
	if (World == nullptr || !World->IsGameWorld())
	{
		return;
	}

	// Filter by activation context: PostLoadMapWithWorld is process-global, so we must check this
	// world belongs to a game instance the activation applies to.
	FWorldContext* WorldContext = GEngine ? GEngine->GetWorldContextFromWorld(World) : nullptr;
	if (WorldContext == nullptr || !ChangeContext.ShouldApplyToWorldContext(*WorldContext))
	{
		return;
	}

	// Component requests are GameInstance-scoped and survive map loads, so we only re-register the
	// entity template here. The destroy-then-register dance recovers from stale handles pointing at
	// the prior world's template registry.
	RegisterEntityTemplateForWorld(World, /*bDestroyExisting=*/true);
}

#if WITH_EDITOR
EDataValidationResult UGameFeatureAction_MassCharactersSetup::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	if (PawnClass.IsNull())
	{
		Result = EDataValidationResult::Invalid;
		Context.AddError(LOCTEXT("MassCharactersSetup_NullPawnClass", "PawnClass is required."));
	}
	if (EntityConfigAsset.IsNull())
	{
		Result = EDataValidationResult::Invalid;
		Context.AddError(LOCTEXT("MassCharactersSetup_NullEntityConfig", "EntityConfigAsset is required."));
	}
	if (PlayerControllerClass.IsNull())
	{
		Result = EDataValidationResult::Invalid;
		Context.AddError(LOCTEXT("MassCharactersSetup_NullPCClass", "PlayerControllerClass is required."));
	}

	return Result;
}
#endif

#undef LOCTEXT_NAMESPACE
