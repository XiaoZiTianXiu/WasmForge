// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNode/UAFConditions/UAFAngleThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFBoolCompareCondition.h"
#include "AnimNode/UAFConditions/UAFDistanceThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFEnumCompareCondition.h"
#include "AnimNode/UAFConditions/UAFFloatCompareCondition.h"
#include "AnimNode/UAFConditions/UAFIntegerCompareCondition.h"
#include "AnimNode/UAFConditions/UAFNameCompareCondition.h"
#include "AnimNode/UAFConditions/UAFObjectIsValidCondition.h"
#include "AnimNode/UAFConditions/UAFQuatThresholdCondition.h"
#include "AnimNode/UAFConditions/UAFTransformThresholdCondition.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "StateTreeNodeBase.h"
#endif

namespace UE::UAF::StateTree::Tests
{

using UE::StateTree::EComparisonOperator;

// ---------------------------------------------------------------------------
// Float Compare (FUAFFloatCompareCondition)
// ---------------------------------------------------------------------------

TEST_CASE("FUAFFloatCompareCondition::Less", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(5.0);
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::GreaterOrEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::GreaterOrEqual;
	Cond.CompareValue.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::NotEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(3.0);
	Cond.Operator = EComparisonOperator::NotEqual;
	Cond.CompareValue.SetConstantValue(3.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::EqualWithTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(10.05);
	Cond.Tolerance = 0.1;

	// |10.0 - 10.05| = 0.05 <= 0.1 -> true
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::EqualWithToleranceFails", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(10.5);
	Cond.Tolerance = 0.1;

	// |10.0 - 10.5| = 0.5 > 0.1 -> false
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::NotEqualWithTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::NotEqual;
	Cond.CompareValue.SetConstantValue(10.05);
	Cond.Tolerance = 0.1;

	// |10.0 - 10.05| = 0.05 <= 0.1 -> not outside tolerance -> false
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::EqualExactNoTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Tolerance = 0 skips the tolerance branch and falls through to CompareNumbers (strict ==).
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(3.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(3.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::Greater", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(5.0);
	Cond.Operator = EComparisonOperator::Greater;
	Cond.CompareValue.SetConstantValue(4.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::LessOrEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(5.0);
	Cond.Operator = EComparisonOperator::LessOrEqual;
	Cond.CompareValue.SetConstantValue(5.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::ToleranceIgnoredForLess", "[UAFStateTree][unit][MustPass]")
{
	// Tolerance must only apply to Equal/NotEqual; Less/Greater/etc. use strict comparison.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(10.05);
	Cond.Tolerance = 0.1;

	// Strict 10.0 < 10.05 -> true, regardless of tolerance.
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::EqualAtToleranceBoundary", "[UAFStateTree][unit][MustPass]")
{
	// Boundary: |diff| == Tolerance should pass (uses <=).
	// Use exactly representable doubles (powers of 2 fractions) to avoid IEEE-754 rounding.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(1.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(1.25);
	Cond.Tolerance = 0.25;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::LessFailsWhenGreater", "[UAFStateTree][unit][MustPass]")
{
	// Mutation guard: symmetric flip of Less case.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(10.0);
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(5.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::GreaterFailsWhenLess", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(4.0);
	Cond.Operator = EComparisonOperator::Greater;
	Cond.CompareValue.SetConstantValue(5.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::LessOrEqualFailsWhenGreater", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(6.0);
	Cond.Operator = EComparisonOperator::LessOrEqual;
	Cond.CompareValue.SetConstantValue(5.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::GreaterOrEqualFailsWhenLess", "[UAFStateTree][unit][MustPass]")
{
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(5.0);
	Cond.Operator = EComparisonOperator::GreaterOrEqual;
	Cond.CompareValue.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::EqualJustInsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Sub-boundary: |diff| < tol -> true.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(1.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(1.125);
	Cond.Tolerance = 0.25;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFFloatCompareCondition::EqualJustOutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Sub-boundary: |diff| > tol -> false. Opposite of EqualAtToleranceBoundary.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(1.0);
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(1.5);
	Cond.Tolerance = 0.25;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::NotEqualAtToleranceBoundary", "[UAFStateTree][unit][MustPass]")
{
	// Boundary of the inverted branch: |diff| == tol should be "equal within tol" -> NotEqual returns false.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(1.0);
	Cond.Operator = EComparisonOperator::NotEqual;
	Cond.CompareValue.SetConstantValue(1.25);
	Cond.Tolerance = 0.25;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFFloatCompareCondition::NegativeValuesLess", "[UAFStateTree][unit][MustPass]")
{
	// Guards against unsigned / abs-value mutations.
	FUAFFloatCompareCondition Cond;
	Cond.Value.SetConstantValue(-5.0);
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(-1.0);
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

// ---------------------------------------------------------------------------
// Integer Compare (FUAFIntegerCompareCondition)
// ---------------------------------------------------------------------------

TEST_CASE("FUAFIntegerCompareCondition::Greater", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(100));
	Cond.Operator = EComparisonOperator::Greater;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(50));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::LessOrEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(50));
	Cond.Operator = EComparisonOperator::LessOrEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(50));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::Less", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(-1));
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(0));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::Equal", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(42));
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(42));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::NotEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(7));
	Cond.Operator = EComparisonOperator::NotEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(3));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::GreaterOrEqual", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(100));
	Cond.Operator = EComparisonOperator::GreaterOrEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(100));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFIntegerCompareCondition::LessFailsWhenGreater", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(100));
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(50));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFIntegerCompareCondition::GreaterOrEqualJustBelow", "[UAFStateTree][unit][MustPass]")
{
	// Boundary: 99 >= 100 -> false. Complements the existing == case.
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(99));
	Cond.Operator = EComparisonOperator::GreaterOrEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(100));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFIntegerCompareCondition::LessOrEqualJustAbove", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(51));
	Cond.Operator = EComparisonOperator::LessOrEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(50));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFIntegerCompareCondition::EqualFailsWhenDifferent", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(1));
	Cond.Operator = EComparisonOperator::Equal;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(2));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFIntegerCompareCondition::NotEqualFailsWhenSame", "[UAFStateTree][unit][MustPass]")
{
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(static_cast<int64>(5));
	Cond.Operator = EComparisonOperator::NotEqual;
	Cond.CompareValue.SetConstantValue(static_cast<int64>(5));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFIntegerCompareCondition::Int64Extremes", "[UAFStateTree][unit][MustPass]")
{
	// Min < Max. Guards against overflow in a subtraction-based comparison mutation.
	FUAFIntegerCompareCondition Cond;
	Cond.Value.SetConstantValue(TNumericLimits<int64>::Min());
	Cond.Operator = EComparisonOperator::Less;
	Cond.CompareValue.SetConstantValue(TNumericLimits<int64>::Max());

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

// ---------------------------------------------------------------------------
// Enum Compare
// ---------------------------------------------------------------------------

TEST_CASE("FUAFEnumCompareCondition::Equal", "[UAFStateTree][unit][MustPass]")
{
	FUAFEnumCompareCondition Cond;
	Cond.Value.SetConstantValue(3);
	Cond.CompareValue.SetConstantValue(3);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFEnumCompareCondition::EqualFailsWhenValuesDiffer", "[UAFStateTree][unit][MustPass]")
{
	FUAFEnumCompareCondition Cond;
	Cond.Value.SetConstantValue(1);
	Cond.CompareValue.SetConstantValue(2);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFEnumCompareCondition::Inverted", "[UAFStateTree][unit][MustPass]")
{
	FUAFEnumCompareCondition Cond;
	Cond.Value.SetConstantValue(3);
	Cond.CompareValue.SetConstantValue(3);
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	// Equal values + NotEqual -> false
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFEnumCompareCondition::NotEqualInverted", "[UAFStateTree][unit][MustPass]")
{
	FUAFEnumCompareCondition Cond;
	Cond.Value.SetConstantValue(1);
	Cond.CompareValue.SetConstantValue(2);
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	// Unequal values + NotEqual -> true
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFEnumCompareCondition::ZeroVsZero", "[UAFStateTree][unit][MustPass]")
{
	// Guards against an "equal only if non-zero" mutation.
	FUAFEnumCompareCondition Cond;
	Cond.Value.SetConstantValue(0);
	Cond.CompareValue.SetConstantValue(0);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

// ---------------------------------------------------------------------------
// Name Compare
// ---------------------------------------------------------------------------

TEST_CASE("FUAFNameCompareCondition::Equal", "[UAFStateTree][unit][MustPass]")
{
	FUAFNameCompareCondition Cond;
	Cond.Value.SetConstantValue(FName(TEXT("TestName")));
	Cond.CompareValue.SetConstantValue(FName(TEXT("TestName")));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFNameCompareCondition::EqualFailsWhenNamesDiffer", "[UAFStateTree][unit][MustPass]")
{
	FUAFNameCompareCondition Cond;
	Cond.Value.SetConstantValue(FName(TEXT("Alpha")));
	Cond.CompareValue.SetConstantValue(FName(TEXT("Beta")));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFNameCompareCondition::Inverted", "[UAFStateTree][unit][MustPass]")
{
	FUAFNameCompareCondition Cond;
	Cond.Value.SetConstantValue(FName(TEXT("Same")));
	Cond.CompareValue.SetConstantValue(FName(TEXT("Same")));
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	// Equal values + NotEqual -> false
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFNameCompareCondition::CaseInsensitive", "[UAFStateTree][unit][MustPass]")
{
	// FName equality is case-insensitive; guards against a refactor to FString comparison.
	FUAFNameCompareCondition Cond;
	Cond.Value.SetConstantValue(FName(TEXT("Foo")));
	Cond.CompareValue.SetConstantValue(FName(TEXT("foo")));

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFNameCompareCondition::NoneEqualsNone", "[UAFStateTree][unit][MustPass]")
{
	FUAFNameCompareCondition Cond;
	// Default-constructed FBindableName constants are NAME_None.

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFNameCompareCondition::NotEqualInverted", "[UAFStateTree][unit][MustPass]")
{
	FUAFNameCompareCondition Cond;
	Cond.Value.SetConstantValue(FName(TEXT("Alpha")));
	Cond.CompareValue.SetConstantValue(FName(TEXT("Beta")));
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	// Unequal names + NotEqual -> true
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFNameCompareCondition::NoneVsNonNone", "[UAFStateTree][unit][MustPass]")
{
	// Guards against an "all-None-match" mutation in NAME_None handling.
	FUAFNameCompareCondition Cond;
	Cond.CompareValue.SetConstantValue(FName(TEXT("Foo")));
	// Value left at default NAME_None.

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Bool Compare (FUAFBoolCompareCondition)
// ---------------------------------------------------------------------------

TEST_CASE("FUAFBoolCompareCondition::TrueEqualsTrue", "[UAFStateTree][unit][MustPass]")
{
	FUAFBoolCompareCondition Cond;
	Cond.Value.SetConstantValue(true);
	Cond.CompareValue.SetConstantValue(true);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFBoolCompareCondition::FalseEqualsFalse", "[UAFStateTree][unit][MustPass]")
{
	FUAFBoolCompareCondition Cond;
	Cond.Value.SetConstantValue(false);
	Cond.CompareValue.SetConstantValue(false);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFBoolCompareCondition::EqualMismatch", "[UAFStateTree][unit][MustPass]")
{
	FUAFBoolCompareCondition Cond;
	Cond.Value.SetConstantValue(true);
	Cond.CompareValue.SetConstantValue(false);

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFBoolCompareCondition::NotEqualMatch", "[UAFStateTree][unit][MustPass]")
{
	FUAFBoolCompareCondition Cond;
	Cond.Value.SetConstantValue(true);
	Cond.CompareValue.SetConstantValue(true);
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFBoolCompareCondition::NotEqualMismatch", "[UAFStateTree][unit][MustPass]")
{
	FUAFBoolCompareCondition Cond;
	Cond.Value.SetConstantValue(true);
	Cond.CompareValue.SetConstantValue(false);
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

// ---------------------------------------------------------------------------
// Distance Threshold
// ---------------------------------------------------------------------------

TEST_CASE("FUAFDistanceThresholdCondition::WithinTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(1.0, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 2.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFDistanceThresholdCondition::OutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(10.0, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 2.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::GreaterThanCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;
	Cond.Operator = EComparisonOperator::Greater;

	Cond.Value.SetConstantValue(FVector(20.0, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Value.SetConstantValue(FVector(5.0, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::GreaterPassesJustShortOfCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	// Tolerance is slack on the comparison, so a distance short of Compare Distance by
	// less than Tolerance still counts as greater.
	FUAFDistanceThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(10.0);
	Cond.Tolerance = 0.25;
	Cond.Operator = EComparisonOperator::Greater;

	Cond.Value.SetConstantValue(FVector(9.875, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Value.SetConstantValue(FVector(9.5, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::LessThanCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;
	Cond.Operator = EComparisonOperator::Less;

	Cond.Value.SetConstantValue(FVector(10.0, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);

	Cond.Value.SetConstantValue(FVector(9.5, 0.0, 0.0));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFDistanceThresholdCondition::GreaterOrEqualAtCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	// At Compare Distance with no slack, GreaterOrEqual passes and Greater does not.
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(10.0, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;
	Cond.Operator = EComparisonOperator::GreaterOrEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Operator = EComparisonOperator::Greater;
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::LessOrEqualAtCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(10.0, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(10.0);
	Cond.Tolerance = 0.0;
	Cond.Operator = EComparisonOperator::LessOrEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Operator = EComparisonOperator::Less;
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::AtToleranceBoundary", "[UAFStateTree][unit][MustPass]")
{
	// distance == tolerance should pass (uses <=).
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(2.0, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 2.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFDistanceThresholdCondition::JustOutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(2.1, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 2.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::ZeroDistanceZeroTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Identical vectors with tol 0 -> true (boundary at 0).
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(1.0, 2.0, 3.0));
	Cond.CompareValue.SetConstantValue(FVector(1.0, 2.0, 3.0));
	Cond.Tolerance = 0.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFDistanceThresholdCondition::NonAxisAlignedOutside", "[UAFStateTree][unit][MustPass]")
{
	// (3,4,0) vs origin -> distance 5. Tol 4 -> false.
	// Guards against an axis-only Abs(X-X) mutation (which would report distance 3).
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(3.0, 4.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 4.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFDistanceThresholdCondition::NonAxisAlignedInside", "[UAFStateTree][unit][MustPass]")
{
	// Same shape as NonAxisAlignedOutside but tol 6 -> true.
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(3.0, 4.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.Tolerance = 6.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFDistanceThresholdCondition::Symmetry", "[UAFStateTree][unit][MustPass]")
{
	// Distance is symmetric; swapping Value/CompareValue must not change the result.
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector::ZeroVector);
	Cond.CompareValue.SetConstantValue(FVector(3.0, 4.0, 0.0));
	Cond.Tolerance = 4.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Quat Threshold
// ---------------------------------------------------------------------------

TEST_CASE("FUAFQuatThresholdCondition::WithinTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFQuatThresholdCondition Cond;
	// Small rotation around Z axis (0.5 degrees)
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 0.5, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFQuatThresholdCondition::OutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFQuatThresholdCondition Cond;
	// Large rotation (45 degrees)
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 45.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::NegatedQuatIsEqual", "[UAFStateTree][unit][MustPass]")
{
	// Q and -Q represent the same rotation; AngularDistance must be ~0.
	// Guards against a refactor to FMath::Acos(Dot) without abs()ing the dot product.
	const FQuat Q(FRotator(0.0, 30.0, 0.0));
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(Q);
	Cond.CompareValue.SetConstantValue(-Q);
	Cond.AngleToleranceDegrees = 0.01;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFQuatThresholdCondition::GreaterThanCompareAngle", "[UAFStateTree][unit][MustPass]")
{
	// 45 degrees apart clears a Compare Angle of 30 but not one of 60.
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 45.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 0.0;
	Cond.Operator = EComparisonOperator::Greater;

	Cond.CompareAngleDegrees.SetConstantValue(30.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareAngleDegrees.SetConstantValue(60.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::LessThanCompareAngle", "[UAFStateTree][unit][MustPass]")
{
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 45.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 0.0;
	Cond.Operator = EComparisonOperator::Less;

	Cond.CompareAngleDegrees.SetConstantValue(60.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareAngleDegrees.SetConstantValue(30.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::EqualAroundCompareAngle", "[UAFStateTree][unit][MustPass]")
{
	// 45 degrees apart matches a Compare Angle of 45 within tolerance, but not one of 50.
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 45.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 0.5;
	Cond.Operator = EComparisonOperator::Equal;

	Cond.CompareAngleDegrees.SetConstantValue(45.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareAngleDegrees.SetConstantValue(50.0);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::JustOutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	// 2 degrees apart, tol 1 -> false. Mirror of WithinTolerance.
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 2.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::Symmetry", "[UAFStateTree][unit][MustPass]")
{
	// AngularDistance is symmetric; swapping Value/CompareValue must not change the result.
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat::Identity);
	Cond.CompareValue.SetConstantValue(FQuat(FRotator(0.0, 2.0, 0.0)));
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::DifferentAxes", "[UAFStateTree][unit][MustPass]")
{
	// 10 degrees on X vs 10 degrees on Y -> angle between is non-trivial (> tol).
	// Guards against a mutation that reads only one axis of the rotation.
	FUAFQuatThresholdCondition Cond;
	Cond.Value.SetConstantValue(FQuat(FRotator(10.0, 0.0, 0.0)));
	Cond.CompareValue.SetConstantValue(FQuat(FRotator(0.0, 10.0, 0.0)));
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Transform Threshold
// ---------------------------------------------------------------------------

TEST_CASE("FUAFTransformThresholdCondition::BothWithinThreshold", "[UAFStateTree][unit][MustPass]")
{
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat(FRotator(0.0, 0.5, 0.0)), FVector(0.5, 0.0, 0.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFTransformThresholdCondition::LocationFar", "[UAFStateTree][unit][MustPass]")
{
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat::Identity, FVector(100.0, 0.0, 0.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFTransformThresholdCondition::RotationFar", "[UAFStateTree][unit][MustPass]")
{
	// Location matches but rotation differs by 45 degrees -> false.
	// Mirror of LocationFar; ensures both legs of the AND gate are exercised.
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat(FRotator(0.0, 45.0, 0.0)), FVector::ZeroVector);
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFTransformThresholdCondition::ScaleIgnored", "[UAFStateTree][unit][MustPass]")
{
	// TestCondition compares location and rotation only; scale is intentionally ignored.
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 2.0, 2.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 0.01;
	Cond.AngleToleranceDegrees = 0.01;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFTransformThresholdCondition::BothWithinThresholdInverted", "[UAFStateTree][unit][MustPass]")
{
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat(FRotator(0.0, 0.5, 0.0)), FVector(0.5, 0.0, 0.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	// Both within threshold + NotEqual -> false
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFTransformThresholdCondition::LocationAtBoundary", "[UAFStateTree][unit][MustPass]")
{
	// distance == LocationTolerance should pass (uses <=). 1^2 == 1^2 is exact.
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat::Identity, FVector(1.0, 0.0, 0.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFTransformThresholdCondition::BothOutsideFails", "[UAFStateTree][unit][MustPass]")
{
	// Both location and rotation far -> false. Guards against an OR-in-place-of-AND mutation.
	FUAFTransformThresholdCondition Cond;
	FTransform TestTransform(FQuat(FRotator(0.0, 45.0, 0.0)), FVector(100.0, 0.0, 0.0));
	Cond.Value.SetConstantValue(TestTransform);
	Cond.CompareValue.SetConstantValue(FTransform::Identity);
	Cond.LocationTolerance = 1.0;
	Cond.AngleToleranceDegrees = 1.0;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Angle Distance Threshold
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAngleThresholdCondition::DegreesWithinTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(10.0f);
	Cond.CompareValue.SetConstantValue(11.0f);
	Cond.Tolerance = 2.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::DegreesWrapAround", "[UAFStateTree][unit][MustPass]")
{
	// Without wrap-around handling, 359 and 1 would be 358 apart; FindDeltaAngleDegrees
	// returns the signed shortest arc, so |delta| = 2.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(359.0f);
	Cond.CompareValue.SetConstantValue(1.0f);
	Cond.Tolerance = 3.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::DegreesOutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(0.0f);
	Cond.CompareValue.SetConstantValue(10.0f);
	Cond.Tolerance = 5.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::RadiansWithinTolerance", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(static_cast<float>(UE_PI / 2.0));
	Cond.CompareValue.SetConstantValue(static_cast<float>(UE_PI / 2.0 + 0.05));
	Cond.Tolerance = 0.1f;
	Cond.Unit = EUAFAngleUnit::Radians;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::RadiansWrapAround", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(static_cast<float>(2.0 * UE_PI - 0.05));
	Cond.CompareValue.SetConstantValue(0.05f);
	Cond.Tolerance = 0.2f;
	Cond.Unit = EUAFAngleUnit::Radians;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::GreaterThanCompareAngleDistance", "[UAFStateTree][unit][MustPass]")
{
	// Wrap-around aware: 350 and 5 are 15 degrees apart, which clears a Compare Angle
	// Distance of 10 but not one of 20.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(350.0f);
	Cond.CompareValue.SetConstantValue(5.0f);
	Cond.Tolerance = 0.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;
	Cond.Operator = EComparisonOperator::Greater;

	Cond.CompareAngleDistance.SetConstantValue(10.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareAngleDistance.SetConstantValue(20.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::LessThanCompareAngleDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(10.0f);
	Cond.CompareValue.SetConstantValue(15.0f);
	Cond.Tolerance = 0.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;
	Cond.Operator = EComparisonOperator::Less;

	Cond.CompareAngleDistance.SetConstantValue(10.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareAngleDistance.SetConstantValue(2.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::EqualAroundCompareAngleDistance", "[UAFStateTree][unit][MustPass]")
{
	// 30 degrees apart matches a Compare Angle Distance of 30 within tolerance; widening the
	// separation to 35 does not.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(0.0f);
	Cond.CompareValue.SetConstantValue(30.0f);
	Cond.CompareAngleDistance.SetConstantValue(30.0f);
	Cond.Tolerance = 1.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;
	Cond.Operator = EComparisonOperator::Equal;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.CompareValue.SetConstantValue(35.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::DegreesAtToleranceBoundary", "[UAFStateTree][unit][MustPass]")
{
	// |delta| == tolerance should pass (uses <=). Integer arguments to FindDeltaAngleDegrees
	// make the result exactly representable.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(10.0f);
	Cond.CompareValue.SetConstantValue(12.0f);
	Cond.Tolerance = 2.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::DegreesJustOutside", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(10.0f);
	Cond.CompareValue.SetConstantValue(12.5f);
	Cond.Tolerance = 2.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::NegativeAnglesOutside", "[UAFStateTree][unit][MustPass]")
{
	// -10 and 10 are 20 degrees apart; tol 5 -> false. Guards against an FMath::Abs misuse
	// that would read |-10| - |10| = 0 and erroneously pass.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(-10.0f);
	Cond.CompareValue.SetConstantValue(10.0f);
	Cond.Tolerance = 5.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::SymmetryWrapAround", "[UAFStateTree][unit][MustPass]")
{
	// Swap Value and CompareValue vs the DegreesWrapAround case; delta magnitude is symmetric.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(1.0f);
	Cond.CompareValue.SetConstantValue(359.0f);
	Cond.Tolerance = 3.0f;
	Cond.Unit = EUAFAngleUnit::Degrees;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFAngleThresholdCondition::RadiansOutsideTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Complements the existing Radians-within cases with an explicit false case.
	FUAFAngleThresholdCondition Cond;
	Cond.Value.SetConstantValue(0.0f);
	Cond.CompareValue.SetConstantValue(1.0f);
	Cond.Tolerance = 0.5f;
	Cond.Unit = EUAFAngleUnit::Radians;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Object Is Valid
// ---------------------------------------------------------------------------

TEST_CASE("FUAFObjectIsValidCondition::NullIsInvalid", "[UAFStateTree][unit][MustPass]")
{
	FUAFObjectIsValidCondition Cond;
	// Default FBindableObject has null constant value

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFObjectIsValidCondition::NullInvertedIsTrue", "[UAFStateTree][unit][MustPass]")
{
	FUAFObjectIsValidCondition Cond;
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFObjectIsValidCondition::ValidIsTrue", "[UAFStateTree][unit][MustPass]")
{
	FUAFObjectIsValidCondition Cond;
	Cond.Value.SetConstantValue(GetTransientPackage());

	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFObjectIsValidCondition::ValidInvertedIsFalse", "[UAFStateTree][unit][MustPass]")
{
	FUAFObjectIsValidCondition Cond;
	Cond.Value.SetConstantValue(GetTransientPackage());
	Cond.Operator = EUAFEqualityOperator::NotEqual;

	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

// ---------------------------------------------------------------------------
// Threshold Equal and NotEqual semantics
// ---------------------------------------------------------------------------

TEST_CASE("FUAFAngleThresholdCondition::EqualNearZeroSeparation", "[UAFStateTree][unit][MustPass]")
{
	// A Compare Angle Distance of zero asks whether the two angles coincide within tolerance.
	FUAFAngleThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(355.0f);
	Cond.CompareAngleDistance.SetConstantValue(0.0f);
	Cond.Tolerance = 5.0f;
	Cond.Operator = EComparisonOperator::Equal;

	Cond.Value.SetConstantValue(350.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Value.SetConstantValue(348.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFAngleThresholdCondition::NotEqualNearZeroSeparation", "[UAFStateTree][unit][MustPass]")
{
	FUAFAngleThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(355.0f);
	Cond.CompareAngleDistance.SetConstantValue(0.0f);
	Cond.Tolerance = 5.0f;
	Cond.Operator = EComparisonOperator::NotEqual;

	Cond.Value.SetConstantValue(350.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);

	Cond.Value.SetConstantValue(348.0f);
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

TEST_CASE("FUAFQuatThresholdCondition::EqualNearZeroSeparation", "[UAFStateTree][unit][MustPass]")
{
	FUAFQuatThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.CompareAngleDegrees.SetConstantValue(0.0);
	Cond.AngleToleranceDegrees = 1.0;
	Cond.Operator = EComparisonOperator::Equal;

	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 0.5, 0.0)));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);

	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 2.0, 0.0)));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);
}

TEST_CASE("FUAFQuatThresholdCondition::NotEqualNearZeroSeparation", "[UAFStateTree][unit][MustPass]")
{
	FUAFQuatThresholdCondition Cond;
	Cond.CompareValue.SetConstantValue(FQuat::Identity);
	Cond.CompareAngleDegrees.SetConstantValue(0.0);
	Cond.AngleToleranceDegrees = 1.0;
	Cond.Operator = EComparisonOperator::NotEqual;

	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 0.5, 0.0)));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == false);

	Cond.Value.SetConstantValue(FQuat(FRotator(0.0, 2.0, 0.0)));
	REQUIRE(Cond.TestCondition_Internal(nullptr) == true);
}

// ---------------------------------------------------------------------------
// Threshold operator truth table
// ---------------------------------------------------------------------------

namespace ThresholdTests
{

static constexpr EComparisonOperator AllOperators[] = {
	EComparisonOperator::Less,
	EComparisonOperator::LessOrEqual,
	EComparisonOperator::Equal,
	EComparisonOperator::NotEqual,
	EComparisonOperator::GreaterOrEqual,
	EComparisonOperator::Greater
};

// Evaluates the condition once per operator, in AllOperators order.
static TArray<bool> RunAllOperators(FUAFDistanceThresholdCondition& Cond)
{
	TArray<bool> Results;
	for (const EComparisonOperator Op : AllOperators)
	{
		Cond.Operator = Op;
		Results.Add(Cond.TestCondition_Internal(nullptr));
	}
	return Results;
}

// Separates the two positions along X by Separation, then compares that separation
// against CompareDistance with Tolerance of slack.
static void SetupSeparation(FUAFDistanceThresholdCondition& Cond, double Separation,
	double CompareDistance, double Tolerance)
{
	Cond.Value.SetConstantValue(FVector(Separation, 0.0, 0.0));
	Cond.CompareValue.SetConstantValue(FVector::ZeroVector);
	Cond.CompareDistance.SetConstantValue(CompareDistance);
	Cond.Tolerance = Tolerance;
}

} // namespace ThresholdTests

TEST_CASE("FUAFDistanceThresholdCondition::TruthTableWellBelowCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	ThresholdTests::SetupSeparation(Cond, /*Separation=*/ 5.0, /*CompareDistance=*/ 10.0, /*Tolerance=*/ 0.1);

	// Less, LessOrEqual, Equal, NotEqual, GreaterOrEqual, Greater
	const TArray<bool> Expected = {
		true, // 5 < 10
		true, // 5 <= 10
		false, // 5 == 10
		true, // 5 != 10
		false, // 5 >= 10
		false // 5 > 10
	};
	REQUIRE(ThresholdTests::RunAllOperators(Cond) == Expected);
}

TEST_CASE("FUAFDistanceThresholdCondition::TruthTableWithinTolerance", "[UAFStateTree][unit][MustPass]")
{
	// Less, LessOrEqual, Equal, NotEqual, GreaterOrEqual, Greater
	const TArray<bool> Expected = {
		true, // Sep < 10 + 0.1
		true, // Sep <= 10 + 0.1
		true, // |Sep - 10| <= 0.1
		false, // Sep is within 0.1 of 10, so not unequal
		true, // Sep >= 10 - 0.1
		true // Sep > 10 - 0.1
	};

	// Every separation inside the tolerance band answers the same way.
	for (const double Separation : { 9.95, 10.0, 10.05 })
	{
		FUAFDistanceThresholdCondition Cond;
		ThresholdTests::SetupSeparation(Cond, Separation, /*CompareDistance=*/ 10.0, /*Tolerance=*/ 0.1);
		REQUIRE(ThresholdTests::RunAllOperators(Cond) == Expected);
	}
}

TEST_CASE("FUAFDistanceThresholdCondition::TruthTableWellAboveCompareDistance", "[UAFStateTree][unit][MustPass]")
{
	FUAFDistanceThresholdCondition Cond;
	ThresholdTests::SetupSeparation(Cond, /*Separation=*/ 20.0, /*CompareDistance=*/ 10.0, /*Tolerance=*/ 0.1);

	// Less, LessOrEqual, Equal, NotEqual, GreaterOrEqual, Greater
	const TArray<bool> Expected = {
		false, // 20 < 10
		false, // 20 <= 10
		false, // 20 == 10
		true, // 20 != 10
		true, // 20 >= 10
		true // 20 > 10
	};
	REQUIRE(ThresholdTests::RunAllOperators(Cond) == Expected);
}

TEST_CASE("FUAFDistanceThresholdCondition::DistanceHasNoDirection", "[UAFStateTree][unit][MustPass]")
{
	// Distance discards direction, so this node cannot order two positions: a point above
	// the target and a point below it at the same separation answer identically.
	FUAFDistanceThresholdCondition Above;
	Above.Value.SetConstantValue(FVector(0.0, 0.0, 20.0));
	Above.CompareValue.SetConstantValue(FVector(0.0, 0.0, 10.0));
	Above.CompareDistance.SetConstantValue(10.0);
	Above.Tolerance = 0.1;

	FUAFDistanceThresholdCondition Below;
	Below.Value.SetConstantValue(FVector(0.0, 0.0, 0.0));
	Below.CompareValue.SetConstantValue(FVector(0.0, 0.0, 10.0));
	Below.CompareDistance.SetConstantValue(10.0);
	Below.Tolerance = 0.1;

	REQUIRE(ThresholdTests::RunAllOperators(Above) == ThresholdTests::RunAllOperators(Below));
}

TEST_CASE("FUAFDistanceThresholdCondition::NearIdenticalPositions", "[UAFStateTree][unit][MustPass]")
{
	// Positions 1e-7 apart against a Compare Distance of zero: the separation sits inside
	// the tolerance band, so Equal passes and NotEqual fails.
	FUAFDistanceThresholdCondition Cond;
	Cond.Value.SetConstantValue(FVector(0.0, 0.0, 9.9999999));
	Cond.CompareValue.SetConstantValue(FVector(0.0, 0.0, 10.0));
	Cond.CompareDistance.SetConstantValue(0.0);
	Cond.Tolerance = 0.1;

	// Less, LessOrEqual, Equal, NotEqual, GreaterOrEqual, Greater
	const TArray<bool> Expected = {
		true, // 1e-7 < 0 + 0.1
		true, // 1e-7 <= 0 + 0.1
		true, // |1e-7 - 0| <= 0.1
		false, // 1e-7 is within 0.1 of 0, so not unequal
		true, // 1e-7 >= 0 - 0.1
		true // a Compare Distance of zero makes this tautological: any separation clears -0.1
	};
	REQUIRE(ThresholdTests::RunAllOperators(Cond) == Expected);
}

#if WITH_EDITOR

// ---------------------------------------------------------------------------
// Compile() RequireBinding enforcement
// ---------------------------------------------------------------------------

namespace CompileTests
{

class FTestCompileContext final : public UE::StateTree::ICompileNodeContext
{
public:
	virtual void AddValidationError(const FText& Message) override { Errors.Add(Message); }
	virtual FStateTreeDataView GetInstanceDataView() const override { return {}; }
	virtual bool HasBindingForProperty(const FName /*PropertyName*/) const override { return false; }

	TArray<FText> Errors;
};

static FUAFPropertyBinding MakeTestBinding()
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Variable;
	return Binding;
}

template <typename TCondition>
static void RequireBindingEnforcedFor()
{
	// Unbound Value -> Invalid + exactly one error
	{
		TCondition Cond;
		FTestCompileContext Ctx;
		const EDataValidationResult Result = Cond.Compile(Ctx);
		REQUIRE(Result == EDataValidationResult::Invalid);
		REQUIRE(Ctx.Errors.Num() == 1);
	}

	// Bound Value -> Valid + no errors
	{
		TCondition Cond;
		Cond.Value.SetBinding(MakeTestBinding());
		FTestCompileContext Ctx;
		const EDataValidationResult Result = Cond.Compile(Ctx);
		REQUIRE(Result == EDataValidationResult::Valid);
		REQUIRE(Ctx.Errors.Num() == 0);
	}
}

} // namespace CompileTests

TEST_CASE("FUAFFloatCompareCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFFloatCompareCondition>();
}

TEST_CASE("FUAFIntegerCompareCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFIntegerCompareCondition>();
}

TEST_CASE("FUAFEnumCompareCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFEnumCompareCondition>();
}

TEST_CASE("FUAFNameCompareCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFNameCompareCondition>();
}

TEST_CASE("FUAFBoolCompareCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFBoolCompareCondition>();
}

TEST_CASE("FUAFDistanceThresholdCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFDistanceThresholdCondition>();
}

TEST_CASE("FUAFQuatThresholdCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFQuatThresholdCondition>();
}

TEST_CASE("FUAFTransformThresholdCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFTransformThresholdCondition>();
}

TEST_CASE("FUAFAngleThresholdCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFAngleThresholdCondition>();
}

TEST_CASE("FUAFObjectIsValidCondition::CompileRequiresBinding", "[UAFStateTree][unit][MustPass]")
{
	CompileTests::RequireBindingEnforcedFor<FUAFObjectIsValidCondition>();
}

#endif // WITH_EDITOR

} // namespace UE::UAF::StateTree::Tests
