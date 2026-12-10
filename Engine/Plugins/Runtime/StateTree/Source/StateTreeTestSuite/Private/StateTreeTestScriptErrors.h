// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"

namespace UE::StateTree::Tests
{

/** Runs Call inside a script frame, as Python does, so RaiseScriptError reaches the capture. @return the raised errors, empty when none. */
inline FString CaptureScriptErrors(TFunction<void()>&& Call)
{
	FScopedScriptExceptionCapture Capture;
	FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
	return Capture.GetCapturedMessage();
}

}
