// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "HAL/PlatformTLS.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "UObject/Script.h"

struct FFrame;
class UObject;

// RAII class that collects the messages of script exceptions broadcast on
// FBlueprintCoreDelegates::OnScriptException for its lifetime. Also claims the exceptions with an
// FScopedClaimScriptException.
class FScopedScriptExceptionCapture
{
public:
	COREUOBJECT_API FScopedScriptExceptionCapture();
	COREUOBJECT_API ~FScopedScriptExceptionCapture();

	FScopedScriptExceptionCapture(const FScopedScriptExceptionCapture&) = delete;
	FScopedScriptExceptionCapture& operator=(const FScopedScriptExceptionCapture&) = delete;
	FScopedScriptExceptionCapture(FScopedScriptExceptionCapture&&) = delete;
	FScopedScriptExceptionCapture& operator=(FScopedScriptExceptionCapture&&) = delete;

	// Messages captured so far, separated by newlines. Empty if none.
	FString GetCapturedMessage() const
	{
		return CapturedMessage;
	}

	// Stops capturing and releases the claim. GetCapturedMessage() keeps what was captured so far.
	COREUOBJECT_API void StopCapturing();

	// Calls Func with a script stack frame on the calling thread. Script errors raised from native
	// code only broadcast OnScriptException when such a frame exists.
	static COREUOBJECT_API void CallWithinScriptContext(TFunction<void()>&& Func);

private:
	void OnScriptException(
		const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info);

	FString GetBackupExceptionMessage(const FString& ExceptionTypeName, const FFrame& StackFrame) const;

	TOptional<FString> GetBlueprintExceptionMessage(
		const FBlueprintExceptionInfo& Info, const FFrame& StackFrame) const;

	void AddToCapturedMessage(const FString& NewMessage);

	FDelegateHandle ScriptExceptionHandle;
	FString CapturedMessage;
	TOptional<FScopedClaimScriptException> ScriptExceptionClaim;
	// UE 5.9: the thread the capture was made on; exceptions raised on other threads are ignored.
	uint32 OwningThreadId = FPlatformTLS::GetCurrentThreadId();
};
