// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Curves/RichCurveScriptMethods.h"
#include "Curves/SimpleCurveScriptMethods.h"
#include "Misc/AutomationTest.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::CurveScripting::Tests
{
	// A failed check raises a script error, which logs an error when there is no script to raise it in
	constexpr EAutomationExpectedErrorFlags::MatchType ExpectedErrorMatch = EAutomationExpectedErrorFlags::Contains;

	template<typename CurveType>
	TArray<float> GetTimes(const CurveType& Curve)
	{
		TArray<float> Times;
		for (const auto& Key : Curve.GetConstRefOfKeys())
		{
			Times.Add(Key.Time);
		}
		return Times;
	}

	template<typename CurveType>
	TArray<float> GetValues(const CurveType& Curve)
	{
		TArray<float> Values;
		for (const auto& Key : Curve.GetConstRefOfKeys())
		{
			Values.Add(Key.Value);
		}
		return Values;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRichCurveScriptMethodsTest, "System.Engine.Curves.ScriptMethods.RichCurve", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FRichCurveScriptMethodsTest::RunTest(const FString& Parameters)
{
	using namespace UE::CurveScripting::Tests;
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const float Infinity = std::numeric_limits<float>::infinity();

	// Raising an error without a script to raise it in logs it, and logs the (empty) script call stack as a second error
	AddExpectedError(TEXT("Script call stack"), ExpectedErrorMatch, 0);

	// Keys are sorted by time
	FRichCurve Curve;
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(3.f, 30.f), FRichCurveKey(1.f, 10.f), FRichCurveKey(2.f, 20.f) });
	TestTrue(TEXT("SetKeys sorts the times"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));
	TestTrue(TEXT("SetKeys keeps each value with its time"), GetValues(Curve) == TArray<float>({ 10.f, 20.f, 30.f }));
	TestEqual(TEXT("GetKeys gets every key"), URichCurveScriptMethods::GetKeys(Curve).Num(), 3);

	// Bad keys are refused, and the curve is left as it was
	AddExpectedError(TEXT("non-finite time"), ExpectedErrorMatch, 2);
	AddExpectedError(TEXT("non-finite value"), ExpectedErrorMatch, 2);
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(0.f, 0.f), FRichCurveKey(NaN, 0.f) });
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(Infinity, 0.f) });
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(0.f, NaN) });
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(0.f, -Infinity) });
	TestTrue(TEXT("A set with a non-finite key leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	FRichCurveKey NonFiniteTangent(0.f, 0.f);
	NonFiniteTangent.ArriveTangent = NaN;
	AddExpectedError(TEXT("non-finite arrive tangent"), ExpectedErrorMatch, 1);
	URichCurveScriptMethods::SetKeys(Curve, { NonFiniteTangent });
	TestTrue(TEXT("A set with a non-finite tangent leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	AddExpectedError(TEXT("More than one key has the time"), ExpectedErrorMatch, 1);
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(5.f, 0.f), FRichCurveKey(5.f, 1.f) });
	TestTrue(TEXT("A set with a repeated time leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	// Adding and removing keys
	URichCurveScriptMethods::AddKey(Curve, 0.f, 0.f);
	URichCurveScriptMethods::AddKey(Curve, 2.5f, 25.f, RCIM_Constant);
	TestTrue(TEXT("AddKey keeps the keys in time order"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 2.5f, 3.f }));
	TestEqual(TEXT("AddKey is linear by default"), (int32)URichCurveScriptMethods::GetKeys(Curve)[0].InterpMode, (int32)RCIM_Linear);
	TestEqual(TEXT("AddKey uses the interpolation mode it is given"), (int32)URichCurveScriptMethods::GetKeys(Curve)[3].InterpMode, (int32)RCIM_Constant);

	AddExpectedError(TEXT("More than one key has the time"), ExpectedErrorMatch, 1);
	URichCurveScriptMethods::AddKey(Curve, 2.f, 99.f);
	TestTrue(TEXT("AddKey with a time already used leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 2.5f, 3.f }));

	AddExpectedError(TEXT("non-finite time"), ExpectedErrorMatch, 1);
	URichCurveScriptMethods::AddKey(Curve, NaN, 0.f);
	TestTrue(TEXT("AddKey with a non-finite time leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 2.5f, 3.f }));

	// A key can't be in the None interpolation mode, which would be evaluated as cubic
	AddExpectedError(TEXT("None interpolation mode"), ExpectedErrorMatch, 1);
	URichCurveScriptMethods::AddKey(Curve, 9.f, 9.f, RCIM_None);
	TestTrue(TEXT("AddKey in the None mode leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 2.5f, 3.f }));

	// UE 5.9: AddKey checks only the new key, and the other keys keep their handles
	{
		FRichCurve Legacy;
		const FKeyHandle First = Legacy.AddKey(0.f, 0.f);
		Legacy.AddKey(1.f, 1.f);
		Legacy.AddKey(1.f, 2.f); // a repeated time, which the script methods refuse to create
		URichCurveScriptMethods::AddKey(Legacy, 2.f, 3.f);
		TestEqual(TEXT("AddKey works on a curve with an older repeated time"), Legacy.GetNumKeys(), 4);
		TestTrue(TEXT("AddKey keeps the other keys' handles"), Legacy.IsKeyHandleValid(First) && Legacy.GetKeyTime(First) == 0.f);
	}

	URichCurveScriptMethods::RemoveKey(Curve, 3);
	TestTrue(TEXT("RemoveKey removes the key at the index"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 3.f }));

	AddExpectedError(TEXT("out of range"), ExpectedErrorMatch, 2);
	URichCurveScriptMethods::RemoveKey(Curve, -1);
	URichCurveScriptMethods::RemoveKey(Curve, 4);
	TestTrue(TEXT("RemoveKey with a bad index leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 3.f }));

	// Keys in the User tangent mode keep their tangents
	FRichCurveKey UserKey(1.f, 5.f);
	UserKey.InterpMode = RCIM_Cubic;
	UserKey.TangentMode = RCTM_User;
	UserKey.TangentWeightMode = RCTWM_WeightedBoth;
	UserKey.ArriveTangent = 3.f;
	UserKey.ArriveTangentWeight = 0.25f;
	UserKey.LeaveTangent = -4.f;
	UserKey.LeaveTangentWeight = 0.75f;
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(0.f, 0.f), UserKey, FRichCurveKey(2.f, 0.f) });
	const FRichCurveKey GotKey = URichCurveScriptMethods::GetKeys(Curve)[1];
	TestEqual(TEXT("User tangent mode is kept"), (int32)GotKey.TangentMode, (int32)RCTM_User);
	TestEqual(TEXT("Arrive tangent is kept"), GotKey.ArriveTangent, 3.f);
	TestEqual(TEXT("Arrive tangent weight is kept"), GotKey.ArriveTangentWeight, 0.25f);
	TestEqual(TEXT("Leave tangent is kept"), GotKey.LeaveTangent, -4.f);
	TestEqual(TEXT("Leave tangent weight is kept"), GotKey.LeaveTangentWeight, 0.75f);

	// Evaluating
	URichCurveScriptMethods::SetKeys(Curve, { FRichCurveKey(0.f, 0.f), FRichCurveKey(1.f, 10.f) });
	TestEqual(TEXT("Evaluate at the first key"), URichCurveScriptMethods::Evaluate(Curve, 0.f), 0.f);
	TestEqual(TEXT("Evaluate between keys"), URichCurveScriptMethods::Evaluate(Curve, 0.5f), 5.f);
	TestEqual(TEXT("Evaluate at the last key"), URichCurveScriptMethods::Evaluate(Curve, 1.f), 10.f);

	AddExpectedError(TEXT("time that isn't finite"), ExpectedErrorMatch, 2);
	URichCurveScriptMethods::Evaluate(Curve, NaN);
	URichCurveScriptMethods::Evaluate(Curve, Infinity);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimpleCurveScriptMethodsTest, "System.Engine.Curves.ScriptMethods.SimpleCurve", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSimpleCurveScriptMethodsTest::RunTest(const FString& Parameters)
{
	using namespace UE::CurveScripting::Tests;
	const float NaN = std::numeric_limits<float>::quiet_NaN();

	// Raising an error without a script to raise it in logs it, and logs the (empty) script call stack as a second error
	AddExpectedError(TEXT("Script call stack"), ExpectedErrorMatch, 0);

	// Keys are sorted by time
	FSimpleCurve Curve;
	USimpleCurveScriptMethods::SetKeys(Curve, { FSimpleCurveKey(3.f, 30.f), FSimpleCurveKey(1.f, 10.f), FSimpleCurveKey(2.f, 20.f) });
	TestTrue(TEXT("SetKeys sorts the times"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));
	TestTrue(TEXT("SetKeys keeps each value with its time"), GetValues(Curve) == TArray<float>({ 10.f, 20.f, 30.f }));
	TestEqual(TEXT("GetKeys gets every key"), USimpleCurveScriptMethods::GetKeys(Curve).Num(), 3);

	// Bad keys are refused, and the curve is left as it was
	AddExpectedError(TEXT("non-finite time"), ExpectedErrorMatch, 1);
	AddExpectedError(TEXT("More than one key has the time"), ExpectedErrorMatch, 1);
	USimpleCurveScriptMethods::SetKeys(Curve, { FSimpleCurveKey(NaN, 0.f) });
	USimpleCurveScriptMethods::SetKeys(Curve, { FSimpleCurveKey(5.f, 0.f), FSimpleCurveKey(5.f, 1.f) });
	TestTrue(TEXT("A refused set leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	// Adding and removing keys
	USimpleCurveScriptMethods::AddKey(Curve, 0.f, 0.f);
	TestTrue(TEXT("AddKey keeps the keys in time order"), GetTimes(Curve) == TArray<float>({ 0.f, 1.f, 2.f, 3.f }));
	USimpleCurveScriptMethods::RemoveKey(Curve, 0);
	TestTrue(TEXT("RemoveKey removes the key at the index"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	AddExpectedError(TEXT("out of range"), ExpectedErrorMatch, 1);
	USimpleCurveScriptMethods::RemoveKey(Curve, 3);
	TestTrue(TEXT("RemoveKey with a bad index leaves the curve unchanged"), GetTimes(Curve) == TArray<float>({ 1.f, 2.f, 3.f }));

	// The interpolation mode is shared by the whole curve, and can't be cubic
	USimpleCurveScriptMethods::SetKeys(Curve, { FSimpleCurveKey(0.f, 0.f), FSimpleCurveKey(1.f, 10.f) });
	TestEqual(TEXT("Linear by default"), (int32)USimpleCurveScriptMethods::GetInterpMode(Curve), (int32)RCIM_Linear);
	TestEqual(TEXT("Evaluate linearly"), USimpleCurveScriptMethods::Evaluate(Curve, 0.5f), 5.f);

	USimpleCurveScriptMethods::SetInterpMode(Curve, RCIM_Constant);
	TestEqual(TEXT("Constant mode is set"), (int32)USimpleCurveScriptMethods::GetInterpMode(Curve), (int32)RCIM_Constant);
	TestEqual(TEXT("Evaluate as constant"), USimpleCurveScriptMethods::Evaluate(Curve, 0.5f), 0.f);

	AddExpectedError(TEXT("only use linear or constant"), ExpectedErrorMatch, 2);
	USimpleCurveScriptMethods::SetInterpMode(Curve, RCIM_Cubic);
	USimpleCurveScriptMethods::SetInterpMode(Curve, RCIM_None);
	TestEqual(TEXT("A refused mode leaves the curve unchanged"), (int32)USimpleCurveScriptMethods::GetInterpMode(Curve), (int32)RCIM_Constant);

	AddExpectedError(TEXT("time that isn't finite"), ExpectedErrorMatch, 1);
	USimpleCurveScriptMethods::Evaluate(Curve, NaN);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
