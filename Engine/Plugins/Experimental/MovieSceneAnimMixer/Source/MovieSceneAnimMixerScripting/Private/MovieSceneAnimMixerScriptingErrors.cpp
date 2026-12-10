// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerScriptingErrors.h"

#include "Kismet/KismetSystemLibrary.h"
#include "UObject/Stack.h"

namespace UE::MovieSceneAnimMixerScripting::Private
{
	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}
}
