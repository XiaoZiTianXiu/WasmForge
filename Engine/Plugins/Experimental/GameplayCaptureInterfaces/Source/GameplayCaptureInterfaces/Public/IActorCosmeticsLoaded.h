// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Features/IModularFeature.h"
#include "UObject/NameTypes.h"

class AActor;

/**
 * Modular feature: signals when an actor's "cosmetic" components have finished loading.
 *
 * Some actors have visual components that spawn asynchronously after the actor itself enters the
 * world (e.g. character pawns whose cosmetic skeletal meshes are constructed by a customization
 * system after a replay scrub). Consumers use this signal to re-apply visibility policy 
 * once the late-spawning components exist.
 *
 */
class IActorCosmeticsLoaded : public IModularFeature
{
public:
	virtual ~IActorCosmeticsLoaded() = default;

	/** Stable name used to register and look up this modular feature. */
	static FName GetFeatureName()
	{
		static const FName Name("ActorCosmeticsLoaded");
		return Name;
	}

	/** Multicast fired when an observed actor's cosmetic components have finished loading. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnActorCosmeticsLoaded, AActor* /*Actor*/);

	/**
	 * Begin observing Actor. Implementers should wire any game-specific signal that means "this
	 * actor's cosmetic components are now ready" (e.g. a character-customization-applied delegate)
	 * and broadcast GetOnActorCosmeticsLoaded() with Actor when it fires.
	 */
	virtual void StartObservingActor(AActor* Actor) = 0;

	/** Stop observing Actor. */
	virtual void StopObservingActor(AActor* Actor) = 0;

	/** Multicast accessor. Subscribers filter to actors they care about. */
	virtual FOnActorCosmeticsLoaded& GetOnActorCosmeticsLoaded() = 0;
};
