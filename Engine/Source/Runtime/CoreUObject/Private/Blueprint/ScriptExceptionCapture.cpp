// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Blueprint/ScriptExceptionCapture.h"

#include "HAL/PlatformTLS.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "ScriptExceptionCaptureScope.h"

namespace
{
	FString FormatFrame(const UObject* Object, const UStruct* Node)
	{
		return Object && Node
			? FString::Printf(TEXT("%s.%s"), *Object->GetName(), *Node->GetName())
			: FString();
	}

	// The function the script call came in through. Empty when there is no tracking parent.
	FString FormatEntryFrame(const FFrame& StackFrame)
	{
		return StackFrame.PreviousTrackingFrame
			? FormatFrame(StackFrame.PreviousTrackingFrame->Object,
				StackFrame.PreviousTrackingFrame->Node)
			: FString();
	}

	// The frame that was executing when the exception was thrown.
	FString FormatThrowingFrame(const FFrame& StackFrame)
	{
		return FormatFrame(StackFrame.Object, StackFrame.Node);
	}
}

FScopedScriptExceptionCapture::FScopedScriptExceptionCapture()
	: ScriptExceptionHandle(
		FBlueprintCoreDelegates::OnScriptException.AddRaw(
			this, &FScopedScriptExceptionCapture::OnScriptException))
{
	ScriptExceptionClaim.Emplace();
}

FScopedScriptExceptionCapture::~FScopedScriptExceptionCapture()
{
	StopCapturing();
}

void FScopedScriptExceptionCapture::StopCapturing()
{
	if (ScriptExceptionHandle.IsValid())
	{
		FBlueprintCoreDelegates::OnScriptException.Remove(ScriptExceptionHandle);
		ScriptExceptionHandle.Reset();
	}
	ScriptExceptionClaim.Reset();
}

void FScopedScriptExceptionCapture::CallWithinScriptContext(TFunction<void()>&& Func)
{
	// Func may trigger a garbage collection, which would otherwise free the scope mid-call.
	TStrongObjectPtr<UScriptExceptionCaptureScope> Scope(NewObject<UScriptExceptionCaptureScope>());
	Scope->CallFunction(MoveTemp(Func));
}

void FScopedScriptExceptionCapture::OnScriptException(
	const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
{
	// UE 5.9: OnScriptException is broadcast on the thread that raised the error; only that of
	// the capture's own thread is its to record (another thread's would race with it and could outlive it).
	if (FPlatformTLS::GetCurrentThreadId() != OwningThreadId)
	{
		return;
	}
	TOptional<FString> ErrorMessage = GetBlueprintExceptionMessage(Info, StackFrame);
	if (ErrorMessage.IsSet())
	{
		AddToCapturedMessage(ErrorMessage.GetValue());
	}
}

FString FScopedScriptExceptionCapture::GetBackupExceptionMessage(
	const FString& ExceptionTypeName, const FFrame& StackFrame) const
{
	// With only a type name to report, prefer the entry frame to say where it came from.
	FString FrameContext = FormatEntryFrame(StackFrame);
	if (FrameContext.IsEmpty())
	{
		FrameContext = FormatThrowingFrame(StackFrame);
	}
	return FrameContext.IsEmpty()
		? ExceptionTypeName
		: FString::Printf(TEXT("%s in %s"), *ExceptionTypeName, *FrameContext);
}

TOptional<FString> FScopedScriptExceptionCapture::GetBlueprintExceptionMessage(
	const FBlueprintExceptionInfo& Info, const FFrame& StackFrame) const
{
	EBlueprintExceptionType::Type ExceptionType = Info.GetType();

	const FText& Description = Info.GetDescription();
	if (!Description.IsEmpty())
	{
		// A user raised error already says what failed. Other exceptions get the throwing frame, since
		// they may come from anywhere under the call.
		const FString FrameContext = ExceptionType == EBlueprintExceptionType::UserRaisedError
			? FString()
			: FormatThrowingFrame(StackFrame);
		return FrameContext.IsEmpty()
			? Description.ToString()
			: FString::Printf(TEXT("%s (in %s)"), *Description.ToString(), *FrameContext);
	}

	const TCHAR* TypeName = LexBlueprintExceptionType(ExceptionType);
	if (!TypeName)
	{
		return TOptional<FString>();
	}
	return GetBackupExceptionMessage(TypeName, StackFrame);
}

void FScopedScriptExceptionCapture::AddToCapturedMessage(const FString& NewMessage)
{
	if (NewMessage.IsEmpty())
	{
		return;
	}
	else if (CapturedMessage.IsEmpty())
	{
		CapturedMessage = NewMessage;
	}
	else
	{
		CapturedMessage += FString::Printf(TEXT("\n%s"), *NewMessage);
	}
}
