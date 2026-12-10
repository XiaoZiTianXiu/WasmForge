// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MidiStutterSequenceFactory.h"
#include "HarmonixMetasound/DataTypes/MidiStutterSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MidiStutterSequenceFactory)

UMidiStutterSequenceFactory::UMidiStutterSequenceFactory()
{
	SupportedClass = UMidiStutterSequence::StaticClass();
	bCreateNew = true;
}

FText UMidiStutterSequenceFactory::GetDisplayName() const
{
	return NSLOCTEXT("MIDI", "MIDIStutterSequenceFactoryName", "MIDI Stutter Sequence");
}

UObject* UMidiStutterSequenceFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMidiStutterSequence>(InParent, Class, Name, Flags, Context);
}
