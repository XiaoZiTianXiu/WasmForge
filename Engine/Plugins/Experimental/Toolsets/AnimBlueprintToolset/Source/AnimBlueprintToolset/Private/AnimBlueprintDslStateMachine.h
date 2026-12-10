// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintDslShared.h"
#include "GraphDsl/DslForm.h"

/**
 * State machines: one entry per machine, holding its entry state, states, conduits and transitions.
 *
 *   (statemachine `Locomotion`
 *     (entry `Idle`)
 *     (state `Idle` (bind Clip (`SequencePlayer` ...)) (bind Out (`StateResult` :`Result` Clip)))
 *     (transition `Idle` `Walk` :`CrossfadeDuration` 0.2 (rule (> (`self.Speed`) 5.0))))
 */
namespace UE::GraphDsl::AnimBlueprintDsl
{
	/** Spells a state machine as a (statemachine ...) form. Reports each node, connection or value the dialect cannot spell. */
	bool RaiseStateMachine(const FEntry& Entry, FDslForm& OutForm, FDiagnostics& Diagnostics);

	/** Reconciles a state machine with a (statemachine ...) form: states, conduits and transitions are
	 *  matched by name, created, or removed, and every rule graph is rebuilt. */
	[[nodiscard]] bool LowerStateMachine(const FEntry& Entry, const FDslForm& Form, FDiagnostics& Diagnostics);
}
