// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"

namespace Harmonix::Dsp::ConsoleCommands
{
	struct FPitchShifter
	{
		static void EnableAll();
		static void DisableAll();

		static bool Enable(FName Name);

		static bool Disable(FName Name);

		static bool IsEnabled(FName Name);

	private:

		static TArray<FName> DisabledPitchShifters;

		FPitchShifter() {};
	};
}