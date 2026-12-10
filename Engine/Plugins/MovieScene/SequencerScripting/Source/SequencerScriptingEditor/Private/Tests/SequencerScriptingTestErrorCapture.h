// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Templates/Function.h"
#include "UObject/Class.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SequencerScripting::Tests
{
	/**
	 * Collects script errors raised while it is alive. It pushes a script frame so UKismetSystemLibrary::RaiseScriptError
	 * reports instead of being skipped, and claims the exception broadcast so other listeners defer to it.
	 * This is the mechanism of UE::ToolsetRegistry::FToolCallExceptionHandler::CaptureErrorsIn, kept local
	 * because this module cannot depend on the optional ToolsetRegistry plugin.
	 */
	struct FScriptErrorCapture
	{
		FScriptErrorCapture()
			: Frame(GetMutableDefault<UKismetSystemLibrary>(),
				UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, RaiseScriptError)), nullptr)
		{
			Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[this](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
				{
					Errors.Add(Info.GetDescription().ToString());
				});
		}

		~FScriptErrorCapture()
		{
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		}

		FScriptErrorCapture(const FScriptErrorCapture&) = delete;
		FScriptErrorCapture& operator=(const FScriptErrorCapture&) = delete;

		TArray<FString> Errors;
		FScopedClaimScriptException Claim;
		FFrame Frame;
		FDelegateHandle Handle;
	};

	/** Runs Func inside a script frame and returns each script error it raised, in order. */
	inline TArray<FString> CaptureScriptErrors(TFunctionRef<void()> Func)
	{
		FScriptErrorCapture Capture;
		Func();
		return MoveTemp(Capture.Errors);
	}

	/** True when exactly one error was raised and it contains Text. */
	inline bool IsSingleError(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.Num() == 1 && Errors[0].Contains(Text);
	}

	/** True when any raised error contains Text. */
	inline bool HasError(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.ContainsByPredicate([Text](const FString& Error) { return Error.Contains(Text); });
	}

	/** True when every raised error contains Text; vacuously true when nothing was raised. */
	inline bool AllErrorsContain(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return !Errors.ContainsByPredicate([Text](const FString& Error) { return !Error.Contains(Text); });
	}
}

#endif
