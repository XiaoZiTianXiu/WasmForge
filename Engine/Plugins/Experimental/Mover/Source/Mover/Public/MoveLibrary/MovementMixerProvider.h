// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"

#include "MovementMixerProvider.generated.h"

class FMovementMixer;
class UMoverComponent;

/**
 * Creates the movement mixer that a mover component's simulation uses (see FMovementMixer).
 * Set one on UMoverComponent::MovementMixerProvider. The component asks it for a mixer at BeginPlay, and notifies it
 * when the mixer is removed.
 * FMovementMixer is a plain C++ class without reflection, so it cannot be set on the component directly. A provider is
 * how you pick a mixer in the editor or from Blueprint.
 */
UCLASS(MinimalAPI, Abstract, EditInlineNew, DefaultToInstanced, BlueprintType)
class UMovementMixerProvider : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Returns the mixer that the simulation should use for this component. Return null to keep the default mixer. Game
	 * thread only.
	 */
	virtual TSharedPtr<FMovementMixer> CreateMixer(UMoverComponent& Mover) { return nullptr; }

	/**
	 * Called when this provider's mixer is removed: when the component ends play, or when another provider replaces
	 * this one. Game thread only.
	 */
	virtual void OnMixerRemoved(UMoverComponent& Mover) {}
};
