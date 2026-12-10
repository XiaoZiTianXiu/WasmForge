// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityConfigAsset.h"
#include "Mass/EntityHandle.h"
#include "MassEntityTemplate.h"
#include "MassCommonTypes.h"
#include "Components/ActorComponent.h"

#include "MassCharacterComponent.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

UENUM()
enum class EMassCharacterSkeletalMeshVisibility : uint8
{
	Hidden,
	TickOnly,
	Visible
};
UENUM()
enum class EMassCharacterCosmeticsState
{
	Loading,
	Waiting,
	Ready,
	Visible
};

/**
 * Used to create a server side Mass representation of a character Pawn. The Mass entity created by this can then be replicated to clients
 * and used to generate lightweight remote character representations.
 */
UCLASS(MinimalAPI, Blueprintable, ClassGroup = Mass)
class UMassCharacterComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	UE_API UMassCharacterComponent();

	UPROPERTY(EditAnywhere, Category = "Mass")
	TObjectPtr<const UMassEntityConfigAsset> EntityConfigAsset;

	void SetEntityHandle(const FMassEntityHandle NewHandle);
	const FMassEntityHandle& GetEntityHandle() const;
	void ClearEntityHandle();

	enum class EEntityState : uint8
	{
		None,
		EntityPendingCreation,
		EntityCreated,
	};

	EEntityState GetCurrentState() const;
	void SetPendingEntityCreation();
	void EntityCreationAborted();

	// Only valid after registration
	FMassEntityTemplateID GetTemplateID() const;
	UE_API FMassNetworkID GetNetID() const;


	bool UpdateCosmeticsReadyState();
	UE_API void SetSkeletalMeshVisibility(EMassCharacterSkeletalMeshVisibility NewVisibility);
	bool IsSkeletalMeshVisible() const;

	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	UE_API virtual void OnRegister() override;
	UE_API virtual void OnUnregister() override;
	UE_API virtual void OnReplicationStartedForIris(const FOnReplicationStartedParams&) override;
	UE_API virtual void OnStopReplicationForIris(const FOnStopReplicationParams&) override;

	EMassCharacterCosmeticsState CurrentCosmeticsState = EMassCharacterCosmeticsState::Loading;
	uint64 FrameCosmeticsInitialized = 0;
	
private:
	void SetupPawnReplicationFilterFragment() const;
	void InvalidateReplicationFilterFragment() const;
	
private:
	FMassEntityHandle CharacterEntityHandle;
	FMassEntityTemplateID TemplateID;

	UPROPERTY(ReplicatedUsing = OnRep_NetID)
	FMassNetworkID NetID;
	
	EEntityState CurrentEntityState = EEntityState::None;

	UFUNCTION()
	UE_API void OnRep_NetID();
};

#undef UE_API
