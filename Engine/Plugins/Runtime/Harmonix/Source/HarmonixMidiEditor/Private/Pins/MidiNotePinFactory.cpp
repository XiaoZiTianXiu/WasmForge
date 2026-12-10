// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MidiNotePinFactory.h"

#include "HarmonixMidi/Blueprint/MidiNote.h"
#include "MidiNotePin.h"

TSharedPtr<class SGraphPin> FMidiNotePinFactory::CreatePin(class UEdGraphPin* InPin) const
{
	const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
	/*
	 * Check if pin is struct, and then check if that pin is of struct type we want to customize
	 */
	if (InPin->PinType.PinCategory == K2Schema->PC_Struct)
	{
		if (InPin->PinType.PinSubCategoryObject == FMidiNote::StaticStruct())
		{
			return SNew(SMidiNotePin, InPin);
		}
	}

	return nullptr;
}
