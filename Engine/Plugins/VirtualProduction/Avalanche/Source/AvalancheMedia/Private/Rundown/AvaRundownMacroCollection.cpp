// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rundown/AvaRundownMacroCollection.h"

bool UAvaRundownMacroCollection::HasBindingFor(const FInputChord& InInputChord) const
{
	for (const FAvaRundownMacroKeyBinding& KeyBinding : KeyBindings)
	{
		if (KeyBinding.InputChord == InInputChord)
		{
			return true;
		}
	}
	return false;
}

int32 UAvaRundownMacroCollection::ForEachBinding(const FInputChord& InInputChord, TFunctionRef<bool(const FAvaRundownMacroKeyBinding&)> InCallback) const
{
	int32 NumBindings = 0;
	for (const FAvaRundownMacroKeyBinding& KeyBinding : KeyBindings)
	{
		if (KeyBinding.InputChord == InInputChord)
		{
			if (InCallback(KeyBinding))
			{
				++NumBindings;
			}
		}
	}
	return NumBindings;
}

int32 UAvaRundownMacroCollection::ForEachCommand(const FInputChord& InInputChord, TFunctionRef<bool(const FAvaRundownMacroCommand&)> InCallback) const
{
	int32 NumCommands = 0;
	for (const FAvaRundownMacroKeyBinding& KeyBinding : KeyBindings)
	{
		if (KeyBinding.InputChord == InInputChord)
		{
			for (const FAvaRundownMacroCommand& Command : KeyBinding.Commands)
			{
				if (InCallback(Command))
				{
					++NumCommands;
				}
			}
		}
	}
	return NumCommands;
}
