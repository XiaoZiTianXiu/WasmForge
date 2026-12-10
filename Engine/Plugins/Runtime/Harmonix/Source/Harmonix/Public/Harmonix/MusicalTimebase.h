// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/ObjectMacros.h"
#include "Misc/EnumRange.h"

#include "MusicalTimebase.generated.h"

UENUM(BlueprintType)
enum class ECalibratedMusicTimebase : uint8
{
	/*
	 * Tells you almost exactly where the audio renderer is right now (smoothed version of the jittery, 
	 * raw position of the audio rendering). Useful for queuing up musical events based on the current
	 * song time.
	 */
	AudioRenderTime,
	
	/*
	 * Tells you what the player is actually hearing & seeing this instant (when properly calibrated). 
	 * Useful for scoring player input.
	 */
	ExperiencedTime,

	/*
	 * Tells you what you should be drawing right now so it appears *in sync with the music.* (when properly calibrated).
	 * Useful for synchronizing animations, ui, and other visuals to the music.
	 */
	VideoRenderTime,

	/*
	 * Tells you exactly where the audio renderer is right now. NOTE: Un-smoothed, jittery,
	 * raw position of the audio rendering. Only useful for debugging!
	 */
	RawAudioRenderTime,

	Count UMETA(Hidden)
};

ENUM_RANGE_BY_COUNT(ECalibratedMusicTimebase, ECalibratedMusicTimebase::Count);
