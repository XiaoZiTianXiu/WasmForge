// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "HarmonixMidi/MidiReceiver.h"
#include "HarmonixMidi/MidiReader.h"
#include "HarmonixMidi/MusicTimeSpecifier.h"
#include "HarmonixMidi/MidiConstants.h"

void IMidiReceiver::SkipCurrentTrack()
{
	check(Reader);
	Reader->SkipCurrentTrack();
}
