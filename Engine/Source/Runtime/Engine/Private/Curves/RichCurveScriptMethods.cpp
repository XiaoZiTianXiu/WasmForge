// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/RichCurveScriptMethods.h"

#include "CurveScriptingPrivate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RichCurveScriptMethods)

using namespace UE::CurveScripting::Private;

TArray<FRichCurveKey> URichCurveScriptMethods::GetKeys(const FRichCurve& Curve)
{
	return Curve.GetCopyOfKeys();
}

float URichCurveScriptMethods::Evaluate(const FRichCurve& Curve, const float Time)
{
	return CheckFiniteTime(Time) ? Curve.Eval(Time) : 0.f;
}

void URichCurveScriptMethods::SetKeys(FRichCurve& Curve, const TArray<FRichCurveKey>& Keys)
{
	TArray<FRichCurveKey> SortedKeys = Keys;
	if (SortAndValidateKeys(SortedKeys))
	{
		Curve.SetKeys(SortedKeys);
	}
}

void URichCurveScriptMethods::AddKey(FRichCurve& Curve, const float Time, const float Value, const ERichCurveInterpMode InterpMode)
{
	// A key in this mode would be evaluated as cubic, as anything other than constant or linear is
	if (InterpMode == RCIM_None)
	{
		RaiseError(TEXT("A key can't use the None interpolation mode; use linear, constant or cubic"));
		return;
	}

	FRichCurveKey Key(Time, Value);
	Key.InterpMode = InterpMode;

	// UE 5.9: check and insert only the new key (UE6 re-checked and rebuilt them all)
	if (ValidateNewKey(Curve.GetConstRefOfKeys(), Key))
	{
		const FKeyHandle Handle = Curve.AddKey(Time, Value);
		Curve.SetKeyInterpMode(Handle, InterpMode, /* bAutoSetTangents */ true);
	}
}

void URichCurveScriptMethods::RemoveKey(FRichCurve& Curve, const int32 Index)
{
	if (CheckKeyIndex(Index, Curve.GetNumKeys()))
	{
		TArray<FRichCurveKey> RemainingKeys = Curve.GetCopyOfKeys();
		RemainingKeys.RemoveAt(Index);
		Curve.SetKeys(RemainingKeys);
	}
}
