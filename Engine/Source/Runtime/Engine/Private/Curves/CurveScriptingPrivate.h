// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Curves/RichCurve.h"
#include "Curves/SimpleCurve.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UObject/Stack.h"

// Shared by URichCurveScriptMethods and USimpleCurveScriptMethods

namespace UE::CurveScripting::Private
{
	/** Raises a script error (a Python exception) when called from script, and logs an error otherwise */
	inline void RaiseError(const FString& Message)
	{
#if !(UE_BUILD_TEST || UE_BUILD_SHIPPING) || WITH_EDITOR
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
			return;
		}
#endif
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
	}

	/** Returns the name of the first field of the key that is NaN or infinite, or nullptr if they are all finite */
	inline const TCHAR* FindNonFiniteField(const FSimpleCurveKey& Key)
	{
		if (!FMath::IsFinite(Key.Time))
		{
			return TEXT("time");
		}
		if (!FMath::IsFinite(Key.Value))
		{
			return TEXT("value");
		}
		return nullptr;
	}

	inline const TCHAR* FindNonFiniteField(const FRichCurveKey& Key)
	{
		if (const TCHAR* Field = FindNonFiniteField(FSimpleCurveKey(Key.Time, Key.Value)))
		{
			return Field;
		}
		if (!FMath::IsFinite(Key.ArriveTangent))
		{
			return TEXT("arrive tangent");
		}
		if (!FMath::IsFinite(Key.ArriveTangentWeight))
		{
			return TEXT("arrive tangent weight");
		}
		if (!FMath::IsFinite(Key.LeaveTangent))
		{
			return TEXT("leave tangent");
		}
		if (!FMath::IsFinite(Key.LeaveTangentWeight))
		{
			return TEXT("leave tangent weight");
		}
		return nullptr;
	}

	/**
	 * Sorts the keys by time (keeping the order of any keys that tie) and checks that they can form a curve:
	 * every field is finite and no two keys have the same time. Raises a script error and returns false if not,
	 * in which case the keys are in an unspecified order.
	 */
	template<typename KeyType>
	bool SortAndValidateKeys(TArray<KeyType>& Keys)
	{
		// Check before sorting, as a NaN time would break the sort's ordering. The index reported is the caller's
		for (int32 Index = 0; Index < Keys.Num(); ++Index)
		{
			if (const TCHAR* Field = FindNonFiniteField(Keys[Index]))
			{
				RaiseError(FString::Printf(TEXT("Key %d has a non-finite %s"), Index, Field));
				return false;
			}
		}

		Keys.StableSort([](const KeyType& A, const KeyType& B) { return A.Time < B.Time; });

		for (int32 Index = 1; Index < Keys.Num(); ++Index)
		{
			if (Keys[Index].Time == Keys[Index - 1].Time)
			{
				RaiseError(FString::Printf(TEXT("More than one key has the time %g"), Keys[Index].Time));
				return false;
			}
		}

		return true;
	}

	/**
	 * UE 5.9: checks only a key to be added to a curve that has Keys: every field finite and no
	 * existing key at its time. Raises a script error and returns false if not. Adding with the curve's own AddKey after
	 * this keeps a curve whose older keys break the rules (a repeated time, a NaN) editable, and keeps the other keys'
	 * handles (an open curve editor's selection); UE6 rebuilt and re-checked every key.
	 */
	template<typename KeyType>
	bool ValidateNewKey(const TArray<KeyType>& Keys, const KeyType& NewKey)
	{
		if (const TCHAR* Field = FindNonFiniteField(NewKey))
		{
			RaiseError(FString::Printf(TEXT("The new key has a non-finite %s"), Field));
			return false;
		}
		for (const KeyType& Key : Keys)
		{
			if (Key.Time == NewKey.Time)
			{
				RaiseError(FString::Printf(TEXT("More than one key has the time %g"), NewKey.Time));
				return false;
			}
		}
		return true;
	}

	/** Raises a script error and returns false if the time is NaN or infinite, which a curve can't be evaluated at */
	inline bool CheckFiniteTime(const float Time)
	{
		if (!FMath::IsFinite(Time))
		{
			RaiseError(TEXT("A curve can't be evaluated at a time that isn't finite"));
			return false;
		}
		return true;
	}

	/** Raises a script error and returns false if the index is not a key of a curve with the given number of keys */
	inline bool CheckKeyIndex(const int32 Index, const int32 NumKeys)
	{
		if (Index < 0 || Index >= NumKeys)
		{
			RaiseError(FString::Printf(TEXT("Key index %d is out of range for a curve with %d keys"), Index, NumKeys));
			return false;
		}
		return true;
	}
}
