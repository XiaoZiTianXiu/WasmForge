// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Internationalization/Text.h"
#include "Misc/AssertionMacros.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

namespace UE::UMGEditor::Tests
{
	/**
	 * One reflected call to a UFUNCTION, made through ProcessEvent so it runs inside a script frame the way Python
	 * and tool dispatch run it. Script errors raised during the call are captured instead of being reported.
	 */
	class FScriptCall
	{
	public:
		FScriptCall(UObject* InTarget, FName FunctionName)
			: Target(InTarget)
			, Function(InTarget->FindFunctionChecked(FunctionName))
			, Params(Function)
		{
		}

		/** The storage of the named parameter or of "ReturnValue"; ValueType must match the property's C++ type. */
		template<typename ValueType>
		ValueType& Param(FName Name)
		{
			FProperty* Property = Function->FindPropertyByName(Name);
			check(Property);
			return *Property->ContainerPtrToValuePtr<ValueType>(Params.GetStructMemory());
		}

		/** Invokes the function and returns the script errors it raised, one per line. */
		FString CallAndCaptureErrors()
		{
			FString Errors;
			FScopedClaimScriptException Claim;
			const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[&Errors](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
				{
					if (!Errors.IsEmpty())
					{
						Errors += TEXT("\n");
					}
					Errors += Info.GetDescription().ToString();
				});
			Target->ProcessEvent(Function, Params.GetStructMemory());
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
			return Errors;
		}

	private:
		UObject* Target;
		UFunction* Function;
		FStructOnScope Params;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
