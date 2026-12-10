// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "UAF/Math/QuatMath.h"

#include <catch2/catch_template_test_macros.hpp>

namespace UE::UAF::Tests::QuatMath
{
	template<typename T>
	T Tolerance()
	{
		return std::is_same_v<T, float> ? T(1.0e-5) : T(1.0e-9);
	}

	// A quaternion and its negation are the same rotation
	template<typename T>
	bool AreRotationsEqual(const UE::Math::TQuat<T>& A, const UE::Math::TQuat<T>& B, T Tolerance)
	{
		const bool bSameSign = FMath::Abs(A.X - B.X) <= Tolerance && FMath::Abs(A.Y - B.Y) <= Tolerance && FMath::Abs(A.Z - B.Z) <= Tolerance && FMath::Abs(A.W - B.W) <= Tolerance;
		const bool bOppositeSign = FMath::Abs(A.X + B.X) <= Tolerance && FMath::Abs(A.Y + B.Y) <= Tolerance && FMath::Abs(A.Z + B.Z) <= Tolerance && FMath::Abs(A.W + B.W) <= Tolerance;
		return bSameSign || bOppositeSign;
	}

	template<typename T>
	UE::Math::TQuat<T> CallVectorScaleRotationAngle(const UE::Math::TQuat<T>& Rotation, T Weight)
	{
		const TVectorRegisterType<T> Result = VectorScaleRotationAngle(VectorLoadAligned(&Rotation), Weight);

		UE::Math::TQuat<T> OutRotation;
		VectorStoreAligned(Result, &OutRotation);
		return OutRotation;
	}

	// Checks the scalar and the vector register versions against the expected rotation
	template<typename T>
	void CheckScaleRotationAngle(const FString& Label, const UE::Math::TQuat<T>& Rotation, T Weight, const UE::Math::TQuat<T>& ExpectedRotation)
	{
		const UE::Math::TQuat<T> ScalarResult = ScaleRotationAngle(Rotation, Weight);
		CHECK_MESSAGE(*FString::Printf(TEXT("%s, scalar: got %s, expected %s"), *Label, *ScalarResult.ToString(), *ExpectedRotation.ToString()), AreRotationsEqual(ScalarResult, ExpectedRotation, Tolerance<T>()));
		CHECK_MESSAGE(*FString::Printf(TEXT("%s, scalar result is normalized"), *Label), ScalarResult.IsNormalized());

		const UE::Math::TQuat<T> VectorResult = CallVectorScaleRotationAngle(Rotation, Weight);
		CHECK_MESSAGE(*FString::Printf(TEXT("%s, vector: got %s, expected %s"), *Label, *VectorResult.ToString(), *ExpectedRotation.ToString()), AreRotationsEqual(VectorResult, ExpectedRotation, Tolerance<T>()));
		CHECK_MESSAGE(*FString::Printf(TEXT("%s, vector result is normalized"), *Label), VectorResult.IsNormalized());
	}

	TEMPLATE_TEST_CASE("UAF.Math.QuatMath.ScaleRotationAngle", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;

		const FVecT Axis = FVecT(1, 2, 3).GetSafeNormal();

		SECTION("The angle scales exactly")
		{
			const T Angle = FMath::DegreesToRadians(T(100));
			const FQuatT Rotation(Axis, Angle);

			const T Weights[] = { T(0), T(0.25), T(1), T(1.5), T(3) };
			for (const T Weight : Weights)
			{
				CheckScaleRotationAngle<T>(FString::Printf(TEXT("w=%.2f"), double(Weight)), Rotation, Weight, FQuatT(Axis, Angle * Weight));
			}
		}

		SECTION("The rotation takes the shortest arc")
		{
			// The negated quaternion is the same 100 degree rotation
			const FQuatT Rotation(Axis, FMath::DegreesToRadians(T(100)));
			const FQuatT NegatedRotation(-Rotation.X, -Rotation.Y, -Rotation.Z, -Rotation.W);
			CheckScaleRotationAngle<T>(TEXT("Negated 100 degrees"), NegatedRotation, T(1.5), FQuatT(Axis, FMath::DegreesToRadians(T(150))));

			// A 300 degree rotation is a -60 degree rotation along the shortest arc
			const FQuatT LongArcRotation(Axis, FMath::DegreesToRadians(T(300)));
			CheckScaleRotationAngle<T>(TEXT("300 degrees"), LongArcRotation, T(1.5), FQuatT(Axis, FMath::DegreesToRadians(T(-90))));
		}

		SECTION("Identity and small angles")
		{
			CheckScaleRotationAngle<T>(TEXT("Identity"), FQuatT::Identity, T(3), FQuatT::Identity);

			const T SmallAngle = T(1.0e-3);
			CheckScaleRotationAngle<T>(TEXT("Small angle"), FQuatT(Axis, SmallAngle), T(2), FQuatT(Axis, SmallAngle * T(2)));
		}

		SECTION("The scalar version normalizes its input")
		{
			const FQuatT Rotation(Axis, FMath::DegreesToRadians(T(100)));
			const FQuatT ScaledRotation = ScaleRotationAngle(Rotation * T(2), T(1.5));
			CHECK(AreRotationsEqual(ScaledRotation, FQuatT(Axis, FMath::DegreesToRadians(T(150))), Tolerance<T>()));
		}
	}
}
