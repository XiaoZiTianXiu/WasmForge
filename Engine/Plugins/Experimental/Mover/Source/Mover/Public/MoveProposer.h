// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "MoveProposer.generated.h"

struct FInstancedMovementModifierGenerateMoveParams;
struct FProposedMove;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UMoveProposer : public UInterface
{
	GENERATED_BODY()
};

/**
 * Optional interface for instanced movement modifier logic (UMovementModifierLogic) that contributes movement. Each substep, every
 * active modifier whose logic implements it proposes a move. The proposed moves are mixed with the layered moves into one stack move,
 * which is then mixed with the movement mode's move. See FMovementMixer::MixPrioritizedMove.
 *
 * Both functions are called inside the activation's execution scope, so the logic's AccessExecutionData returns the data of the
 * activation being asked. Data written there is kept in the substep's output state.
 */
class IMoveProposer
{
	GENERATED_BODY()

public:
	/**
	 * Proposes this activation's move for the substep. Set OutProposedMove.MixMode to choose how it combines with the other moves; it
	 * starts as EMoveMixMode::AdditiveVelocity. As with layered moves, OutProposedMove.PreferredMode is only honored on the activation's
	 * first substep. May change the activation's data through AccessExecutionData, but it can be called more than once for the same
	 * simulation time (see UMovementModifierLogic), so don't accumulate onto the data.
	 * @return false to propose nothing this substep.
	 */
	virtual bool GenerateMove(const FInstancedMovementModifierGenerateMoveParams& Params, FProposedMove& OutProposedMove) const = 0;

	/** Priority for resolving conflicting override moves: the highest wins, then the earliest to start. */
	virtual uint8 GetMovePriority() const { return 0; }
};
