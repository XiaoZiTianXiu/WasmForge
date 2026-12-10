// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMCore/RigVMScriptErrors.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Logging/LogMacros.h"
#include "Misc/AssertionMacros.h"
#include "RigVMModule.h"
#include "UObject/Stack.h"

namespace UE::RigVM::Private
{
	bool CanRaiseScriptError()
	{
#if !(UE_BUILD_TEST || UE_BUILD_SHIPPING) || WITH_EDITOR
		return FFrame::GetThreadLocalTopStackFrame() != nullptr;
#else
		// RaiseScriptError has no body in a Test or Shipping build without the editor, so the caller takes the native path and still reports
		return false;
#endif
	}

	void RaiseScriptError(const FString& InMessage)
	{
		UKismetSystemLibrary::RaiseScriptError(InMessage);
	}

	void LogError(const FString& InMessage)
	{
		UE_LOG(LogRigVM, Error, TEXT("%s"), *InMessage);
	}
}

namespace UE::RigVM
{
	void RaiseScriptErrorOrLog(const FString& InMessage, const FScriptErrorLogCategory& InLogCategory)
	{
		if (Private::CanRaiseScriptError())
		{
			UKismetSystemLibrary::RaiseScriptError(InMessage);
		}
		else
		{
			UE_LOG_REF(InLogCategory, Error, TEXT("%s"), *InMessage);
		}
	}

	void RaiseScriptWarningOrLog(const FString& InMessage, const FScriptErrorLogCategory& InLogCategory)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			FFrame::KismetExecutionMessage(*InMessage, ELogVerbosity::Warning);
		}
		else
		{
			UE_LOG_REF(InLogCategory, Warning, TEXT("%s"), *InMessage);
		}
	}
}
