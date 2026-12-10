// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoveLibrary/MovementMixer.h"
#include "LayeredMove.h"
#include "LayeredMoveBase.h"
#include "MoverLog.h"
#include "MoverTypes.h"

FMovementMixer::FMovementMixer()
	: CurrentHighestPriority(0)
	, CurrentLayeredMoveStartTime(TNumericLimits<double>::Max())
{
}

FMovementMixer::~FMovementMixer() = default;

void FMovementMixer::MixLayeredMove(const FLayeredMoveBase& ActiveMove, const FProposedMove& MoveStep, FProposedMove& OutCumulativeMove)
{
	MixPrioritizedMove(MoveStep, ActiveMove.Priority, ActiveMove.StartSimTimeMs, OutCumulativeMove);
}

void FMovementMixer::MixLayeredMove(const FLayeredMoveInstance& ActiveMove, const FProposedMove& MoveStep, FProposedMove& OutCumulativeMove)
{
	MixPrioritizedMove(MoveStep, ActiveMove.GetPriority(), ActiveMove.GetStartingTimeMs(), OutCumulativeMove);
}

void FMovementMixer::MixPrioritizedMove(const FProposedMove& MoveStep, uint8 Priority, double StartSimTimeMs, FProposedMove& OutCumulativeMove)
{
	if (OutCumulativeMove.PreferredMode != MoveStep.PreferredMode && !OutCumulativeMove.PreferredMode.IsNone() && !MoveStep.PreferredMode.IsNone())
	{
		UE_LOGF(LogMover, Log, "Multiple moves are conflicting with preferred modes. %ls will override %ls",
			*MoveStep.PreferredMode.ToString(), *OutCumulativeMove.PreferredMode.ToString());
	}

	if (MoveStep.bHasDirIntent && OutCumulativeMove.MixMode != EMoveMixMode::OverrideAll && Priority >= CurrentHighestPriority)
	{
		if (OutCumulativeMove.bHasDirIntent)
		{
			UE_LOGF(LogMover, Log, "Multiple moves are setting direction intent and the move with highest priority will be used.");
		}
				
		OutCumulativeMove.bHasDirIntent = MoveStep.bHasDirIntent;
		OutCumulativeMove.DirectionIntent = MoveStep.DirectionIntent;
	}

	if (MoveStep.MixMode == EMoveMixMode::OverrideVelocity)
	{
		if (CheckPriority(Priority, StartSimTimeMs, CurrentHighestPriority, CurrentLayeredMoveStartTime))
		{
			if (OutCumulativeMove.MixMode == EMoveMixMode::OverrideVelocity || OutCumulativeMove.MixMode == EMoveMixMode::OverrideAll)
			{
				UE_LOGF(LogMover, Log, "Multiple moves with Override mix mode are active simultaneously. The move with the highest priority will take effect.");
			}

			if (!MoveStep.PreferredMode.IsNone() && OutCumulativeMove.MixMode != EMoveMixMode::OverrideAll)
			{
				OutCumulativeMove.PreferredMode = MoveStep.PreferredMode;
			}
				
			OutCumulativeMove.MixMode = EMoveMixMode::OverrideVelocity;
			OutCumulativeMove.LinearVelocity  = MoveStep.LinearVelocity;
			OutCumulativeMove.AngularVelocityDegrees = MoveStep.AngularVelocityDegrees;
		}
	}
	else if (MoveStep.MixMode == EMoveMixMode::AdditiveVelocity)
	{
		if (OutCumulativeMove.MixMode != EMoveMixMode::OverrideVelocity && OutCumulativeMove.MixMode != EMoveMixMode::OverrideAll)
		{
			if (!MoveStep.PreferredMode.IsNone())
			{
				OutCumulativeMove.PreferredMode = MoveStep.PreferredMode;
			}

			OutCumulativeMove.LinearVelocity += MoveStep.LinearVelocity;
			OutCumulativeMove.AngularVelocityDegrees += MoveStep.AngularVelocityDegrees;
		}
	}
	else if (MoveStep.MixMode == EMoveMixMode::OverrideAll)
	{
		if (CheckPriority(Priority, StartSimTimeMs, CurrentHighestPriority, CurrentLayeredMoveStartTime))
		{
			if (OutCumulativeMove.MixMode == EMoveMixMode::OverrideVelocity || OutCumulativeMove.MixMode == EMoveMixMode::OverrideAll)
			{
				UE_LOGF(LogMover, Log, "Multiple moves with Override mix mode are active simultaneously. The move with the highest priority will take effect.");
			}
				
			OutCumulativeMove = MoveStep;
			OutCumulativeMove.MixMode = EMoveMixMode::OverrideAll;
		}
	}
	else if (MoveStep.MixMode == EMoveMixMode::OverrideAllExceptVerticalVelocity)
	{
		if (CheckPriority(Priority, StartSimTimeMs, CurrentHighestPriority, CurrentLayeredMoveStartTime))
		{
			if (OutCumulativeMove.MixMode == EMoveMixMode::OverrideVelocity || OutCumulativeMove.MixMode == EMoveMixMode::OverrideAll || OutCumulativeMove.MixMode == EMoveMixMode::OverrideAllExceptVerticalVelocity)
			{
				UE_LOGF(LogMover, Log, "Multiple moves with Override mix mode are active simultaneously. The move with the highest priority will take effect.");
			}

			OutCumulativeMove = MoveStep;
			OutCumulativeMove.MixMode = EMoveMixMode::OverrideAllExceptVerticalVelocity;
		}
	}
	else
	{
		ensureMsgf(false, TEXT("Unhandled move mix mode was found."));
	}
}
void FMovementMixer::MixProposedMoves(const FProposedMove& MoveToMix, FVector UpDirection, FProposedMove& OutCumulativeMove)
{
	if (MoveToMix.bHasDirIntent && OutCumulativeMove.MixMode != EMoveMixMode::OverrideAll)
	{
		OutCumulativeMove.bHasDirIntent = MoveToMix.bHasDirIntent;
		OutCumulativeMove.DirectionIntent = MoveToMix.DirectionIntent;
	}

	// Combine movement parameters from layered moves into what the mode wants to do
	if (MoveToMix.MixMode == EMoveMixMode::OverrideAll)
	{
		OutCumulativeMove = MoveToMix;
	}
	else if (MoveToMix.MixMode == EMoveMixMode::AdditiveVelocity)
	{
		OutCumulativeMove.LinearVelocity += MoveToMix.LinearVelocity;
		OutCumulativeMove.AngularVelocityDegrees += MoveToMix.AngularVelocityDegrees;
	}
	else if (MoveToMix.MixMode == EMoveMixMode::OverrideVelocity)
	{
		OutCumulativeMove.LinearVelocity = MoveToMix.LinearVelocity;
		OutCumulativeMove.AngularVelocityDegrees = MoveToMix.AngularVelocityDegrees;
	}
	else if (MoveToMix.MixMode == EMoveMixMode::OverrideAllExceptVerticalVelocity)
	{
		const FVector IncomingVerticalVelocity = MoveToMix.LinearVelocity.ProjectOnToNormal(UpDirection);
		const FVector IncomingNonVerticalVelocity = MoveToMix.LinearVelocity - IncomingVerticalVelocity;
		const FVector ExistingVerticalVelocity = OutCumulativeMove.LinearVelocity.ProjectOnToNormal(UpDirection);

		OutCumulativeMove = MoveToMix;
		OutCumulativeMove.LinearVelocity = IncomingNonVerticalVelocity + ExistingVerticalVelocity;
	}
	else
	{
		ensureMsgf(false, TEXT("Unhandled move mix mode was found."));
	}
}
void FMovementMixer::ResetMixerState()
{
	CurrentHighestPriority = 0;
	CurrentLayeredMoveStartTime = TNumericLimits<double>::Max();
}
bool FMovementMixer::CheckPriority(const FLayeredMoveBase* LayeredMove, uint8& InOutHighestPriority, double& InOutCurrentLayeredMoveStartTimeMs)
{
	if (LayeredMove->Priority > InOutHighestPriority)
	{
		InOutHighestPriority = LayeredMove->Priority;
		InOutCurrentLayeredMoveStartTimeMs = LayeredMove->StartSimTimeMs;
		return true;
	}
	if (LayeredMove->Priority == InOutHighestPriority && LayeredMove->StartSimTimeMs < InOutCurrentLayeredMoveStartTimeMs)
	{
		InOutCurrentLayeredMoveStartTimeMs = LayeredMove->StartSimTimeMs;
		return true;
	}

	return false;
}
bool FMovementMixer::CheckPriority(const uint8 LayeredMovePriority, const double LayeredMoveStartTimeMs, uint8& InOutHighestPriority, double& InOutCurrentLayeredMoveStartTimeMs)
{
	if (LayeredMovePriority > InOutHighestPriority)
	{
		InOutHighestPriority = LayeredMovePriority;
		InOutCurrentLayeredMoveStartTimeMs = LayeredMoveStartTimeMs;
		return true;
	}
	if (LayeredMovePriority == InOutHighestPriority && LayeredMoveStartTimeMs < InOutCurrentLayeredMoveStartTimeMs)
	{
		InOutCurrentLayeredMoveStartTimeMs = LayeredMoveStartTimeMs;
		return true;
	}

	return false;
}