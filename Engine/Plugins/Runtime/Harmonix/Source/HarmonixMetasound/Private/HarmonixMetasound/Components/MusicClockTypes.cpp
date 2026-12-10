// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMetasound/Components/MusicClockTypes.h"
#include "HarmonixMetasound/Components/WallClockMusicClockDriver.h"
#include "HarmonixMetasound/Components/MetasoundMusicClockDriver.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MusicClockTypes)

TSharedPtr<FMusicClockDriverBase> FWallClockMusicClockSettings::MakeInstance(UObject* WorldContextObj) const
{
	return MakeShared<FWallClockMusicClockDriver>(WorldContextObj, *this);
}

TSharedPtr<FMusicClockDriverBase> FMetasoundMusicClockSettings::MakeInstance(UObject* WorldContextObj) const
{
	return MakeShared<FMetasoundMusicClockDriver>(WorldContextObj, *this);
}
