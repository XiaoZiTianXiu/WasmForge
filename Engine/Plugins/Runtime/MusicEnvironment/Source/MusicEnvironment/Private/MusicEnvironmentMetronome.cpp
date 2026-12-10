// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MusicEnvironmentMetronome.h"

// Add default functionality here for any IMovieSceneMetronome functions that are not pure virtual.

#include UE_INLINE_GENERATED_CPP_BY_NAME(MusicEnvironmentMetronome)
void IMusicEnvironmentMetronome::SetMusicMap(UFrameBasedMusicMap* InMusicMap)
{
	MusicMap = TStrongObjectPtr<UFrameBasedMusicMap>(InMusicMap);
	OnMusicMapSet();
}

bool IMusicEnvironmentMetronome::SetTempo(const float Bpm)
{
	if (MusicMap.IsValid() && !MusicMap->IsSimple())
	{
		return false;
	}
	return OnSetTempo(Bpm);
}

void IMusicEnvironmentMetronome::SetSpeed(float Speed)
{
	OnSetSpeed(Speed);
}

void IMusicEnvironmentMetronome::SetVolume(float InVolume)
{
	OnSetVolume(InVolume);
}

void IMusicEnvironmentMetronome::SetMuted(bool bInMuted)
{
	OnSetMuted(bInMuted);
}



