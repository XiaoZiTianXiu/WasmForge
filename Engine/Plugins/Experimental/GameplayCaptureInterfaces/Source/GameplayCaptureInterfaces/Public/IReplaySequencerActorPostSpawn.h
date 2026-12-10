// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "UObject/NameTypes.h"

class AActor;

/**
 * Modular feature: invoked by the replay LevelSequence cue handler immediately after it has
 * scrubbed an actor spawned by a Sequencer template (collision/physics disabled per the
 * GameplayCapture.ReplayCollisionMode CVar). Implementers inject game-specific behavior on the
 * post-spawn actor - for example, locking an AFortAthenaVehicle's sleep state so subsequent
 * WakeUp() calls don't restore physics simulation, deactivating an AI controller, etc.
 *
 * The cue handler fans the call out to every registered implementation. Implementations are
 * expected to be cheap and to self-filter by actor type (downcast and early-return on mismatch).
 *
 */
class IReplaySequencerActorPostSpawn : public IModularFeature
{
public:
	virtual ~IReplaySequencerActorPostSpawn() = default;

	/** Stable name used to register and look up this modular feature. */
	static FName GetFeatureName()
	{
		static const FName Name("ReplaySequencerActorPostSpawn");
		return Name;
	}

	/**
	 * Called once per Sequencer-spawned actor after the cue handler has applied its initial scrub.
	 * Implementers should treat Actor as game-thread-only and self-filter by type.
	 */
	virtual void OnSequencerActorPostSpawn(AActor* Actor) = 0;
};
