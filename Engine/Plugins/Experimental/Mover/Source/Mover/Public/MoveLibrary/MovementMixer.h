// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoverTypes.h"

struct FLayeredMoveBase;
struct FLayeredMoveInstance;
struct FMoverSimContext;
struct FMoverTickStartData;
struct FProposedMove;

/**
 * The data passed to FMovementMixer::FinalizeMoveMix for one substep:
 * - StartState: the substep's start state.
 * - TimeStep: the substep's time step, which is the time that the moves cover.
 * - SimContext: the simulation.
 * - ModeMove and StackMove: the two moves that were mixed together. Each one is null when that side contributed
 *   nothing.
 */
struct FMoverFinalMixContext
{
	const FMoverTickStartData& StartState;
	FMoverTimeStep TimeStep;
	const FMoverSimContext& SimContext;
	// The current mode's move
	const FProposedMove* ModeMove = nullptr;
	// The result of mixing all the layered moves together, without the current mode's move.
	const FProposedMove* StackMove = nullptr;
};

/**
 * Mixes the moves of each substep, in three stages:
 * 1. Mixes all the layered moves, and the moves proposed by instanced movement modifiers, into one stack move.
 * 2. Mixes the stack move into the current mode's move.
 * 3. Runs a final pass on the result (FinalizeMoveMix).
 * The simulation owns the mixer (UMoverSimulation::GetMovementMixer). Its state machine uses it on every substep.
 */
class FMovementMixer
{
public:
	MOVER_API FMovementMixer();
	MOVER_API virtual ~FMovementMixer();

	/** In charge of mixing Layered Move proposed moves into a cumulative proposed move based on mix mode and priority.*/
	MOVER_API virtual void MixLayeredMove(const FLayeredMoveBase& ActiveMove, const FProposedMove& MoveStep, FProposedMove& OutCumulativeMove);

	/** In charge of mixing Layered Move proposed moves into a cumulative proposed move based on mix mode and priority.*/
	MOVER_API virtual void MixLayeredMove(const FLayeredMoveInstance& ActiveMove, const FProposedMove& MoveStep, FProposedMove& OutCumulativeMove);

	/**
	 * Mixes one move of the stack into the cumulative stack move, by its mix mode. Conflicting overrides go to the highest
	 * Priority, then to the earliest StartSimTimeMs. Both MixLayeredMove overloads mix through this, as do instanced movement
	 * modifiers that propose moves (IMoveProposer).
	 */
	MOVER_API virtual void MixPrioritizedMove(const FProposedMove& MoveStep, uint8 Priority, double StartSimTimeMs, FProposedMove& OutCumulativeMove);

	/** In charge of mixing proposed moves together. Is similar to MixLayeredMove but is only responsible for mixing proposed moves instead of layered moves. */
	MOVER_API virtual void MixProposedMoves(const FProposedMove& MoveToMix, FVector UpDirection, FProposedMove& OutCumulativeMove);

	/** Resets all state used for mixing. Should be called before or after finished mixing moves. */
	MOVER_API virtual void ResetMixerState();

	/**
	 * Final pass over the substep's move, just before the move is executed. Runs once per substep.
	 * InOutMove is the result of mixing the mode's move with the layered move stack, after applying the layered moves'
	 * residual velocity and clamping.
	 * Override this and write to InOutMove to replace the result with your own final mix. The default implementation
	 * leaves the move unchanged.
	 */
	virtual void FinalizeMoveMix(const FMoverFinalMixContext& Context, FProposedMove& InOutMove) {}

protected:
	// Stores the current highest priority we've hit during this round of mixing. Will get reset. Note: Currently only used for mixing layered moves
	uint8 CurrentHighestPriority;

	// Earliest start time of the layered move with highest priority. Used to help break ties of moves with same priority. Note: Currently only used for mixing layered moves
	double CurrentLayeredMoveStartTime;

	/**
	 * Helper function for layered move mixing to check priority and start time if priority is the same.
	 * Returns true if this layered move should take priority given current HighestPriority and CurrentLayeredMoveStartTimeMs
	 */
	static bool CheckPriority(const FLayeredMoveBase* LayeredMove, uint8& InOutHighestPriority, double& InOutCurrentLayeredMoveStartTimeMs);
	static bool CheckPriority(uint8 LayeredMovePriority, double LayeredMoveStartTimeMs, uint8& InOutHighestPriority, double& InOutCurrentLayeredMoveStartTimeMs);
};
