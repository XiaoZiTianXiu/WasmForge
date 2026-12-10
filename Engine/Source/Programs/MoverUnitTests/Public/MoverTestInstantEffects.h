// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InstantMovementEffect.h"
#include "MoverTestInstantEffects.generated.h"

/**
 * Test instant movement effect to exercise the sim context-aware apply path from the movement simulation state machine
 */
USTRUCT()
struct FTestContextAwareInstantEffect : public FInstantMovementEffect
{
	GENERATED_BODY()

	virtual bool ApplyMovementEffect(FApplyInstantMovementEffectParams& ApplyEffectParams) override;
	virtual FInstantMovementEffect* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	/** Movement mode this effect forces the output state into, so tests can observe that the write propagated. */
	FName ModeToForce = NAME_None;

	int32 ApplyCallCount = 0;
	bool bSawSimulationContext = false;
};

/**
 * Test instant movement effect that overrides only the deprecated apply function, standing in for effects written
 * before the params overload existed. It is reached solely through the base implementation's forwarding, so it is
 * what guards that compatibility path. Deliberately does NOT override the params overload: doing so would replace
 * the forwarding default and leave the legacy path untested.
 */
USTRUCT()
struct FTestLegacyInstantEffect : public FInstantMovementEffect
{
	GENERATED_BODY()

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual bool ApplyMovementEffect(FApplyMovementEffectParams& ApplyEffectParams, FMoverSyncState& OutputState) override;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	virtual FInstantMovementEffect* Clone() const override { return new FTestLegacyInstantEffect(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	/**
	 * Counts calls to the deprecated overload. This harness has no UMoverComponent, so the legacy params'
	 * component fields are always null here - reaching this override at all is what proves FInstantMovementEffect
	 * still forwards new-style calls to legacy overrides.
	 */
	int32 ApplyCallCount = 0;
};
