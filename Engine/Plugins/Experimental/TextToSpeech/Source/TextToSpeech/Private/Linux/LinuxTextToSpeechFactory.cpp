// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if PLATFORM_LINUX
#include "Linux/LinuxTextToSpeechFactory.h"
#include "Flite/FliteTextToSpeech.h"

TSharedRef<FTextToSpeechBase> FLinuxTextToSpeechFactory::Create()
{
	return MakeShared<FFliteTextToSpeech>();
}
#endif
