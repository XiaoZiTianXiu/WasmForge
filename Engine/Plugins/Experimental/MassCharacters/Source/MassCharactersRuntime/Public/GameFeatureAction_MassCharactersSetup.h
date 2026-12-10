// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "GameFeatureAction.h"
#include "GameFeaturesSubsystem.h"
#include "Templates/SharedPointer.h"

#include "GameFeatureAction_MassCharactersSetup.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

class APawn;
class APlayerController;
class UMassCharacterClientConfigComponent;
class UMassCharacterComponent;
class UMassEntityConfigAsset;
struct FComponentRequestHandle;
struct FWorldContext;

/**
 * Wires up one Mass Characters archetype: registers the entity config's cvar prefixes, registers
 * the entity template with each matching world, and injects UMassCharacterComponent on the pawn
 * class plus UMassCharacterClientConfigComponent on the PlayerController class via Modular
 * Gameplay. One archetype per GFA instance; drop multiple GFAs to register multiple archetypes.
 */
UCLASS(MinimalAPI, meta = (DisplayName = "Mass Characters Setup"))
class UGameFeatureAction_MassCharactersSetup final : public UGameFeatureAction
{
	GENERATED_BODY()

public:
	UE_API virtual void OnGameFeatureActivating(FGameFeatureActivatingContext& Context) override;
	UE_API virtual void OnGameFeatureDeactivating(FGameFeatureDeactivatingContext& Context) override;

#if WITH_EDITOR
	UE_API virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	/** Pawn class to inject the Mass Character Component onto. */
	UPROPERTY(EditAnywhere, Category = "Mass Characters")
	TSoftClassPtr<APawn> PawnClass;

	/** Entity config asset describing the Mass entity template for this archetype. */
	UPROPERTY(EditAnywhere, Category = "Mass Characters")
	TSoftObjectPtr<UMassEntityConfigAsset> EntityConfigAsset;

	/** PlayerController class to inject the cvar-config component onto. */
	UPROPERTY(EditAnywhere, Category = "Mass Characters")
	TSoftClassPtr<APlayerController> PlayerControllerClass;

	/** Override the injected pawn-side component class. Empty defaults to UMassCharacterComponent. */
	UPROPERTY(EditAnywhere, Category = "Mass Characters", AdvancedDisplay)
	TSoftClassPtr<UMassCharacterComponent> PawnComponentClass;

	/** Override the injected PC-side component class. Empty defaults to UMassCharacterClientConfigComponent. */
	UPROPERTY(EditAnywhere, Category = "Mass Characters", AdvancedDisplay)
	TSoftClassPtr<UMassCharacterClientConfigComponent> ClientConfigComponentClass;

private:
	/** Owns the request-handle lifetimes for one activation-context-worth of component injections. */
	struct FContextState
	{
		TArray<TSharedPtr<FComponentRequestHandle>> ComponentRequestHandles;
		FDelegateHandle GameInstanceStartHandle;
		FDelegateHandle PostLoadMapWithWorldHandle;
	};

	void AddToWorld(const FWorldContext& WorldContext, FContextState& State);

	/** Registers the entity template against World. Called for each world the activation context
	 *  applies to, including maps loaded into an existing game instance. */
	void RegisterEntityTemplateForWorld(class UWorld* World, bool bDestroyExisting);

	void HandleGameInstanceStart(class UGameInstance* GameInstance, FGameFeatureStateChangeContext ChangeContext);

	void HandlePostLoadMapWithWorld(class UWorld* World, FGameFeatureStateChangeContext ChangeContext);

	/** Shared teardown used by Deactivate and the double-activation guard in Activate. */
	void CleanupContext(const FGameFeatureStateChangeContext& Context);

	TMap<FGameFeatureStateChangeContext, FContextState> ContextStates;
};

#undef UE_API
