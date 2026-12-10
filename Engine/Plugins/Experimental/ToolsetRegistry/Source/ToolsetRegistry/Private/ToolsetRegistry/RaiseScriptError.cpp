// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/RaiseScriptError.h"

#include "ToolsetRegistry/Module.h"

#if WITH_EDITOR
#include "Kismet/KismetSystemLibrary.h"
#elif IS_PROGRAM
#include "Blueprint/BlueprintExceptionInfo.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#else
#include "UObject/Stack.h"
#endif

void UE::ToolsetRegistry::RaiseScriptError(const FString& ErrorMessage)
{
#if WITH_EDITOR
	// Editor targets link Engine (see ToolsetRegistry.Build.cs), so delegate to the canonical
	// UKismetSystemLibrary implementation -- same OnScriptException broadcast, no risk of
	// drift from the Engine copy if it changes.
	UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
#elif IS_PROGRAM && !(UE_BUILD_TEST || UE_BUILD_SHIPPING)
	if (FFrame* TopFrame = FFrame::GetThreadLocalTopStackFrame())
	{
		const FBlueprintExceptionInfo ExceptionInfo(EBlueprintExceptionType::UserRaisedError, FText::FromString(ErrorMessage));
		FBlueprintCoreDelegates::ThrowScriptException(TopFrame->Object, *TopFrame, ExceptionInfo);
	}
#elif !(UE_BUILD_TEST || UE_BUILD_SHIPPING)
	// Non-editor, non-Program path: Engine is not a link dependency, so use the log fallback.
	if (FFrame* TopFrame = FFrame::GetThreadLocalTopStackFrame())
	{
		UE_LOGF(LogToolsetRegistry, Error, "%ls:\n%ls", *ErrorMessage, *TopFrame->GetStackTrace());
	}
#endif
}
