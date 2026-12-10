// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassRepresentationActorManagement.h"
#include "MassCharactersRepresentationActorManagement.generated.h"

struct FMassCommandBuffer;
enum class EMassActorSpawnRequestAction : uint8;
enum class EMassActorEnabledType : uint8;

UCLASS(MinimalAPI)
class UMassCharactersRepresentationActorManagement : public UMassRepresentationActorManagement
{
	GENERATED_BODY()

public:


	/**
	 * Enable/disable a spawned actor for a mass entity
	 * @param EnabledType is the type of enabling to do on this actor
	 * @param Actor is the actual actor to perform enabling type on
	 * @param EntityIdx is the entity index currently processing
	 * @param CommandBuffer to queue up anything that is thread sensitive
	 */
	virtual void SetActorEnabled(const EMassActorEnabledType EnabledType, AActor& Actor, const int32 EntityIdx, FMassCommandBuffer& CommandBuffer) const override
	{
		// Intentionally blank — MassCharacters activates/deactivates pawns independently via
		// UMassCharacterSubsystem / UMassCharacterComponent rather than through UMassRepresentationProcessor.
	}

	/**
	 * Teleports the actor at the specified transform by preserving its velocity and without collision.
	 * The destination will be adjusted to fit an existing capsule.
	 * @param Transform is the new actor's transform
	 * @param Actor is the actual actor to teleport
	 * @param CommandBuffer to queue up anything that is thread sensitive
	 */
	virtual void TeleportActor(const FTransform& Transform, AActor& Actor, FMassCommandBuffer& CommandBuffer) const override
	{
		// Intentionally blank — MassCharacters aligns actors to Mass transforms independently
		// rather than relying on UMassRepresentationProcessor's teleport path.
	}

};
