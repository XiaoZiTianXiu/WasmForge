// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include <portmidi.h>

DECLARE_LOG_CATEGORY_EXTERN(LogMIDIDevice, Verbose, All);

namespace MIDIDeviceInternal
{
	// Returns error text for the given PmError
	static FString ParsePmError(const PmError& InError)
	{
		FString ErrorText = ANSI_TO_TCHAR(Pm_GetErrorText(InError));
		if(InError == pmHostError)
		{
			char ErrorTextBuffer[1024];
			Pm_GetHostErrorText(ErrorTextBuffer, 1024);
			ErrorText = ANSI_TO_TCHAR(ErrorTextBuffer);
		}
		return ErrorText;
	}
}
