// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "HarmonixMidi/MidiVoiceId.h"


FCriticalSection FMidiVoiceGeneratorBase::GeneratorIdLock;
uint32 FMidiVoiceGeneratorBase::NextGeneratorId = 1;

FMidiVoiceGeneratorBase::FMidiVoiceGeneratorBase()
{
	FScopeLock Lock(&GeneratorIdLock);
	IdBits = NextGeneratorId++;
	if (NextGeneratorId >= (1L << IdWidth))
	{
		NextGeneratorId = 1;
	}
	IdBits <<= (32 - IdWidth);
}

