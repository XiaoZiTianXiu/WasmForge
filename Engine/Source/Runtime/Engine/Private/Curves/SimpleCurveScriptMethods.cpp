// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/SimpleCurveScriptMethods.h"

#include "CurveScriptingPrivate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SimpleCurveScriptMethods)

using namespace UE::CurveScripting::Private;

TArray<FSimpleCurveKey> USimpleCurveScriptMethods::GetKeys(const FSimpleCurve& Curve)
{
	return Curve.GetCopyOfKeys();
}

float USimpleCurveScriptMethods::Evaluate(const FSimpleCurve& Curve, const float Time)
{
	return CheckFiniteTime(Time) ? Curve.Eval(Time) : 0.f;
}

void USimpleCurveScriptMethods::SetKeys(FSimpleCurve& Curve, const TArray<FSimpleCurveKey>& Keys)
{
	TArray<FSimpleCurveKey> SortedKeys = Keys;
	if (SortAndValidateKeys(SortedKeys))
	{
		Curve.SetKeys(SortedKeys);
	}
}

void USimpleCurveScriptMethods::AddKey(FSimpleCurve& Curve, const float Time, const float Value)
{
	// UE 5.9: check and insert only the new key (UE6 re-checked and rebuilt them all)
	if (ValidateNewKey(Curve.GetConstRefOfKeys(), FSimpleCurveKey(Time, Value)))
	{
		Curve.AddKey(Time, Value);
	}
}

void USimpleCurveScriptMethods::RemoveKey(FSimpleCurve& Curve, const int32 Index)
{
	if (CheckKeyIndex(Index, Curve.GetNumKeys()))
	{
		TArray<FSimpleCurveKey> RemainingKeys = Curve.GetCopyOfKeys();
		RemainingKeys.RemoveAt(Index);
		Curve.SetKeys(RemainingKeys);
	}
}

ERichCurveInterpMode USimpleCurveScriptMethods::GetInterpMode(const FSimpleCurve& Curve)
{
	return Curve.GetKeyInterpMode();
}

void USimpleCurveScriptMethods::SetInterpMode(FSimpleCurve& Curve, const ERichCurveInterpMode Mode)
{
	// Cubic needs tangents, which a simple curve has none of, and anything other than constant is evaluated as linear, so None would behave as linear
	if (Mode != RCIM_Linear && Mode != RCIM_Constant)
	{
		RaiseError(TEXT("A simple curve can only use linear or constant interpolation"));
		return;
	}
	Curve.SetKeyInterpMode(Mode);
}
