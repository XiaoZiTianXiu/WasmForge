// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMetasound/DataTypes/MusicTimestamp.h"

#include "HarmonixMidi/BarMap.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MusicTimestamp)

bool UMusicTimestampBlueprintLibrary::IsMusicTimestamp(const FMetaSoundOutput& Output)
{
	return Output.IsType<FMusicTimestamp>();
}

FMusicTimestamp UMusicTimestampBlueprintLibrary::GetMusicTimestamp(const FMetaSoundOutput& Output, bool& Success)
{
	FMusicTimestamp Timestamp;
	Success = Output.Get(Timestamp);
	return Timestamp;
}

REGISTER_METASOUND_DATATYPE(FMusicTimestamp, "MusicTimestamp")
