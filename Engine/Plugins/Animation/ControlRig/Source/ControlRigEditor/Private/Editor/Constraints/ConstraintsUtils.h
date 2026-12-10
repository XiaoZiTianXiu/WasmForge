// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"

class AActor;
class FControlRigEditMode;
class ISequencer;
class UWorld;

namespace UE::ControlRigEditor::ConstraintsUtils
{
/** The world of the current level editing viewport, or null if there is none. */
UWorld* GetCurrentWorld();

/**
 * The currently selected actors.
 *
 * NOTE: we query the level directly rather than the editor selection set because control actors are Temporary Editor
 * Actors and are therefore not added to the selection list.
 */
TArray<AActor*> GetCurrentSelection();

/** The current sequencer, but only if it has a focused sequence with a valid movie scene; null otherwise. */
TWeakPtr<ISequencer> GetSequencerChecked();
}
