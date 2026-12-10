// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Templates/SharedPointerFwd.h"

class ISequencer;
class FExtender;

namespace UE::TakeRecorder
{
class FHitchViewModel_AnalyzedData;
	
/**
 * Extends Sequencer view options adding:
 * - Show Frame Drop Markers
 * - Show Catchup Ranges
 * - Clear Recording Integrity Markers and Ranges 
 */
void ExtendSequencerViewOptionsWithHitchVisualization();

/**
 * Extends the top-time slider context menu with:
 * - Clear Recording Integrity Markers and Ranges
 */
void ExtendSequencerTimeSliderContextMenu();

/** Handles the FTakeRecorderCommands::Get().ClearRecordingIntegrityData. */
void Execute_ClearRecordingIntegrityData(TWeakPtr<ISequencer> InSequencer);
/** Whether FTakeRecorderCommands::Get().ClearRecordingIntegrityData can be executed, i.e. movie scene is not read-only. */
bool CanExecute_ClearRecordingIntegrityData(TWeakPtr<ISequencer> InSequencer);
}

#endif