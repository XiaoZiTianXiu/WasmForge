// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class FText;

/**
 * This is the "ViewModel" for the warning icon displayed in the cockpit next to the FPS selection.
 * 
 * The warning icon warns the user to configure the same FPS for recording and timecode provider because hitch visualization relies
 * on this (until UE-315784 is implemented).
 */
namespace UE::TakeRecorder::HitchProtectionFrameRateModel
{
/** @return Whether to show the warning icon. */
bool ShouldShowFrameRateWarning();

/** @return The tooltip text to show when the user hovers the warning icon. */
FText GetMismatchedFrameRateWarningTooltipText();
};
