// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/UnrealString.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

namespace UE::LevelSequenceEditor::Tests
{
	/**
	 * One reflected call to a UFUNCTION, made through ProcessEvent so it runs inside a script frame the way
	 * Python and tool dispatch run it. Script errors raised during the call are captured instead of being
	 * reported to other listeners.
	 */
	class FScriptCall
	{
	public:
		FScriptCall(UObject* InTarget, FName FunctionName)
			: Target(InTarget)
			, Function(InTarget->FindFunctionChecked(FunctionName))
		{
			Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Function->GetStructureSize(), 1), Function->GetMinAlignment()));
			Function->InitializeStruct(Params);
		}

		~FScriptCall()
		{
			Function->DestroyStruct(Params);
			FMemory::Free(Params);
		}

		FScriptCall(const FScriptCall&) = delete;
		FScriptCall& operator=(const FScriptCall&) = delete;

		/** The storage of the named parameter or of "ReturnValue"; ValueType must match the property's C++ type. */
		template<typename ValueType>
		ValueType& Param(FName Name)
		{
			FProperty* Property = Function->FindPropertyByName(Name);
			check(Property);
			return *Property->ContainerPtrToValuePtr<ValueType>(Params);
		}

		/** Invokes the function and returns the script errors it raised, one per line. */
		FString CallAndCaptureErrors()
		{
			FString Errors;
			ErrorCount = 0;
			FScopedClaimScriptException Claim;
			const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[this, &Errors](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
				{
					if (!Errors.IsEmpty())
					{
						Errors += TEXT("\n");
					}
					Errors += Info.GetDescription().ToString();
					++ErrorCount;
				});
			Target->ProcessEvent(Function, Params);
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
			return Errors;
		}

		/** The number of script errors the last CallAndCaptureErrors call captured. */
		int32 GetErrorCount() const
		{
			return ErrorCount;
		}

	private:
		UObject* Target;
		UFunction* Function;
		uint8* Params = nullptr;
		int32 ErrorCount = 0;
	};
}

#endif
