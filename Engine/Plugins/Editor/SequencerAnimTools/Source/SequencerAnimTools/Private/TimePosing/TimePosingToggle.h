// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::AIE::TimePosing
{
	class FTimePosingSequencerExtension;

	/**
	 * Canonical entry point for toggling Time Posing.
	 *
	 * Resolves the active Sequencer (via UE::AnimationEditMode::GetSequencer), looks up its
	 * FTimePosingSequencerExtension, and flips its active flag. All other entry points -
	 * the ControlRig toolkit button, the Curve Editor tool menu entry, and (eventually) a
	 * keyboard hotkey - route through this single function so behavior is identical.
	 */
	void ToggleActiveSequencerTimePosing();

	/** @return true if Time Posing is currently active on the active Sequencer. */
	bool IsActiveSequencerTimePosingActive();

	/** @return true if there is an active Sequencer that hosts the Time Posing extension. */
	bool CanToggleActiveSequencerTimePosing();

	/** @return the Time Posing extension on the active Sequencer, or nullptr. */
	FTimePosingSequencerExtension* FindActiveSequencerTimePosingExtension();
}
