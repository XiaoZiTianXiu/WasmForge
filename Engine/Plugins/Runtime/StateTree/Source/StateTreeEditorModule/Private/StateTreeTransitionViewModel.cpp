// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTransitionViewModel.h"

#include "StateTree.h"
#include "Misc/NotNull.h"
#include "Misc/StringOutputDevice.h"

#define LOCTEXT_NAMESPACE "StateTreeEditor"

void FStateTreeTransitionViewModel::HandleOnTransitionsAdded(const UStateTreeState* OwningState, const TSet<FGuid>& TransitionID) const
{
	OnTransitionsAdded.Broadcast(OwningState, TransitionID);
}

void FStateTreeTransitionViewModel::HandleOnTransitionsRemoved(const UStateTreeState* OwningState, const TSet<FGuid>& TransitionIDs) const
{
	OnTransitionsRemoved.Broadcast(OwningState, TransitionIDs);
}

void FStateTreeTransitionViewModel::HandleOnTransitionsMoved(const UStateTreeState* OwningState, const TSet<FGuid>& TransitionIDs) const
{
	OnTransitionsMoved.Broadcast(OwningState, TransitionIDs);
}

void FStateTreeTransitionViewModel::HandleOnTransitionModified(const UStateTreeState* OwningState, const FGuid& TransitionID) const
{
	OnTransitionModified.Broadcast(OwningState, TransitionID);
}

#undef LOCTEXT_NAMESPACE
