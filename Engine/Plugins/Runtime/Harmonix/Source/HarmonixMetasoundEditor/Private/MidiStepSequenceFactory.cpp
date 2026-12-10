// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MidiStepSequenceFactory.h"
#include "HarmonixMetasound/DataTypes/MidiStepSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MidiStepSequenceFactory)

UMidiStepSequenceFactory::UMidiStepSequenceFactory()
{
	SupportedClass = UMidiStepSequence::StaticClass();
	bCreateNew = true;
}

FText UMidiStepSequenceFactory::GetDisplayName() const
{
	return NSLOCTEXT("MIDI", "MIDIStepSequenceFactoryName", "MIDI Step Sequence");
}

UObject* UMidiStepSequenceFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMidiStepSequence>(InParent, Class, Name, Flags, Context);
}
