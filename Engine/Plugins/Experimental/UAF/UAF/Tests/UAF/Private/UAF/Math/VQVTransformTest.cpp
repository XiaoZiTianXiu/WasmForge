// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Math/Transform.h"
#include "UAF/Math/VQVTransform.h"

#include <catch2/catch_template_test_macros.hpp>
#include <type_traits>

// ---------------------------------------------------------------------------
// TVQVTransform unit tests
//
// TVQVTransform derives from UE::Math::TTransform<T> and adds no state of its
// own, so its FTransform coercion constructors must reproduce the source
// transform - including non-uniform scale - to within the precision of the
// source. UE::Math::TTransform<T> is therefore the reference these tests
// cross-validate against for both the float and double specializations.
// ---------------------------------------------------------------------------

namespace UE::UAF::Tests
{
	namespace
	{
		// Float accumulates noticeably more error than double, so the comparison
		// tolerance is type dependent.
		template<typename T>
		constexpr T VQVTolerance()
		{
			if constexpr (std::is_same_v<T, float>)
			{
				return T(1.e-2);
			}
			else
			{
				return T(1.e-6);
			}
		}

		template<typename T>
		struct FVQVSample
		{
			UE::Math::TRotator<T> Rotator;
			UE::Math::TVector<T> Translation;
			UE::Math::TVector<T> Scale;
		};

		// A spread of rotations, translations and scales. Unlike TVQSTransform,
		// TVQVTransform stores the full scale vector, so non-uniform and negative
		// (determinant-flipping) scales must survive the coercion intact.
		template<typename T>
		TArray<FVQVSample<T>> MakeVQVSamples()
		{
			using FRot = UE::Math::TRotator<T>;
			using FVec = UE::Math::TVector<T>;

			TArray<FVQVSample<T>> Samples;
			Samples.Add({ FRot(0, 0, 0),      FVec(0, 0, 0),     FVec(1, 1, 1) });
			Samples.Add({ FRot(0, 0, 0),      FVec(10, -20, 30), FVec(1, 1, 1) });
			Samples.Add({ FRot(30, 45, 60),   FVec(0, 0, 0),     FVec(2, 2, 2) });
			Samples.Add({ FRot(15, 25, 35),   FVec(1, 2, 3),     FVec(1, 2, 3) });
			Samples.Add({ FRot(-20, 140, 75), FVec(-7, 8, -9),   FVec(0.5, 1.5, 2.5) });
			Samples.Add({ FRot(10, 20, 30),   FVec(4, 5, 6),     FVec(-1.5, 2, 0.25) });
			return Samples;
		}

		template<typename T>
		UE::Math::TTransform<T> MakeVQVXform(const FVQVSample<T>& Sample)
		{
			return UE::Math::TTransform<T>(UE::Math::TQuat<T>::MakeFromRotator(Sample.Rotator), Sample.Translation, Sample.Scale);
		}

		template<typename T>
		TArray<UE::Math::TVector<T>> MakeVQVTestPoints()
		{
			using FVec = UE::Math::TVector<T>;
			return { FVec(0, 0, 0), FVec(1, 0, 0), FVec(0, 1, 0), FVec(0, 0, 1), FVec(1, 2, 3), FVec(-4, 5, -6), FVec(100, -50, 25) };
		}

		template<typename T>
		void ExpectVQVVectorEqual(const FString& Label, const UE::Math::TVector<T>& Got, const UE::Math::TVector<T>& Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Got.ToString(), *Expected.ToString()), Got.Equals(Expected, Tolerance));
		}

		template<typename T>
		void ExpectVQVMatrixEqual(const FString& Label, const UE::Math::TMatrix<T>& Got, const UE::Math::TMatrix<T>& Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s:\n got %s\n expected %s"), *Label, *Got.ToString(), *Expected.ToString()), Got.Equals(Expected, Tolerance));
		}

		// A quaternion and its negation represent the same rotation, so this is the
		// correct comparison when validating rotational results.
		template<typename T>
		void ExpectVQVQuatRotationEqual(const FString& Label, const UE::Math::TQuat<T>& Got, const UE::Math::TQuat<T>& Expected, T Tolerance)
		{
			const bool bSameSign = FMath::Abs(Got.X - Expected.X) <= Tolerance && FMath::Abs(Got.Y - Expected.Y) <= Tolerance && FMath::Abs(Got.Z - Expected.Z) <= Tolerance && FMath::Abs(Got.W - Expected.W) <= Tolerance;
			const bool bFlippedSign = FMath::Abs(Got.X + Expected.X) <= Tolerance && FMath::Abs(Got.Y + Expected.Y) <= Tolerance && FMath::Abs(Got.Z + Expected.Z) <= Tolerance && FMath::Abs(Got.W + Expected.W) <= Tolerance;
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Got.ToString(), *Expected.ToString()), bSameSign || bFlippedSign);
		}
	} // namespace

	TEMPLATE_TEST_CASE("UAF.Math.VQVTransform.CoercionFromFTransform", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQV = TVQVTransform<T>;
		using FVecT = UE::Math::TVector<T>;

		const T Tol = VQVTolerance<T>();

		// A float source only carries float precision, even when coercing into the
		// double specialization, so that path needs the float tolerance.
		const T FloatSourceTol = (T)VQVTolerance<float>();

		const TArray<FVecT> Points = MakeVQVTestPoints<T>();

		// There is one non-template overload per source precision so that either
		// FTransform precision can feed either TVQVTransform specialization.
		static_assert(std::is_constructible_v<FVQV, FTransform3f>, "TVQVTransform must be constructible from a float FTransform.");
		static_assert(std::is_constructible_v<FVQV, FTransform3d>, "TVQVTransform must be constructible from a double FTransform.");

		// The coercion is explicit: TVQVTransform restricts the base FTransform API
		// (notably it hides Inverse()), so silently adopting an FTransform would let
		// the unsupported operations back in by accident.
		static_assert(!std::is_convertible_v<FTransform3f, FVQV>, "Coercion from a float FTransform must be explicit.");
		static_assert(!std::is_convertible_v<FTransform3d, FVQV>, "Coercion from a double FTransform must be explicit.");

		SECTION("Coercing an FTransform preserves every component, including non-uniform scale")
		{
			int32 Index = 0;
			for (const FVQVSample<T>& Sample : MakeVQVSamples<T>())
			{
				const FString Where = FString::Printf(TEXT("sample %d"), Index);
				const UE::Math::TTransform<T> Reference = MakeVQVXform<T>(Sample);

				// The same transform expressed in each of the two source precisions.
				const FTransform3f SourceFloat(Reference);
				const FTransform3d SourceDouble(Reference);

				const auto CheckCoerced = [&](const TCHAR* Label, const FVQV& Coerced, T Tolerance)
				{
					ExpectVQVQuatRotationEqual<T>(FString::Printf(TEXT("%s rotation %s"), Label, *Where), Coerced.GetRotation(), Reference.GetRotation(), Tolerance);
					ExpectVQVVectorEqual<T>(FString::Printf(TEXT("%s translation %s"), Label, *Where), Coerced.GetTranslation(), Sample.Translation, Tolerance);

					// The full scale vector must survive - no truncation to a scalar.
					ExpectVQVVectorEqual<T>(FString::Printf(TEXT("%s scale %s"), Label, *Where), Coerced.GetScale(), Sample.Scale, Tolerance);
					ExpectVQVVectorEqual<T>(FString::Printf(TEXT("%s GetScale3D %s"), Label, *Where), Coerced.GetScale3D(), Sample.Scale, Tolerance);

					// Behavioral equivalence with the source is the guarantee that matters.
					CHECK_MESSAGE(*FString::Printf(TEXT("%s equals source %s"), Label, *Where), Coerced.Equals(Reference, Tolerance));
					ExpectVQVMatrixEqual<T>(FString::Printf(TEXT("%s ToMatrixWithScale %s"), Label, *Where), Coerced.ToMatrixWithScale(), Reference.ToMatrixWithScale(), Tolerance);
					for (const FVecT& Point : Points)
					{
						ExpectVQVVectorEqual<T>(FString::Printf(TEXT("%s TransformPosition %s point %s"), Label, *Where, *Point.ToString()), Coerced.TransformPosition(Point), Reference.TransformPosition(Point), Tolerance);
						ExpectVQVVectorEqual<T>(FString::Printf(TEXT("%s TransformVector %s point %s"), Label, *Where, *Point.ToString()), Coerced.TransformVector(Point), Reference.TransformVector(Point), Tolerance);
					}
				};

				CheckCoerced(TEXT("FTransform3f coercion"), FVQV(SourceFloat), FloatSourceTol);
				CheckCoerced(TEXT("FTransform3d coercion"), FVQV(SourceDouble), Tol);
				++Index;
			}
		}

		SECTION("Coercing the identity FTransform yields the identity")
		{
			CHECK(FVQV(FTransform3f::Identity).Equals(UE::Math::TTransform<T>::Identity, Tol));
			CHECK(FVQV(FTransform3d::Identity).Equals(UE::Math::TTransform<T>::Identity, Tol));
		}

		SECTION("A coerced transform is valid and NaN-free")
		{
			const UE::Math::TTransform<T> Reference = MakeVQVXform<T>(MakeVQVSamples<T>()[4]);
			const FTransform3f SourceFloat(Reference);
			const FTransform3d SourceDouble(Reference);

			const FVQV FromFloat(SourceFloat);
			CHECK_FALSE(FromFloat.ContainsNaN());
			CHECK(FromFloat.IsValid());

			const FVQV FromDouble(SourceDouble);
			CHECK_FALSE(FromDouble.ContainsNaN());
			CHECK(FromDouble.IsValid());
		}

		SECTION("A coerced transform composes like the FTransform it came from")
		{
			// Coercion is mostly used to move existing FTransform data into the UAF
			// types, so the result has to keep behaving like an FTransform once it is
			// fed back into transform math.
			const TArray<FVQVSample<T>> Samples = MakeVQVSamples<T>();
			const int32 PairIndices[][2] = { {2, 3}, {3, 4}, {4, 5}, {1, 2} };

			for (const auto& Pair : PairIndices)
			{
				const UE::Math::TTransform<T> ReferenceA = MakeVQVXform<T>(Samples[Pair[0]]);
				const UE::Math::TTransform<T> ReferenceB = MakeVQVXform<T>(Samples[Pair[1]]);
				const FString Where = FString::Printf(TEXT("pair (%d,%d)"), Pair[0], Pair[1]);

				const FTransform3d SourceA(ReferenceA);
				const FTransform3d SourceB(ReferenceB);
				const FVQV A(SourceA);
				const FVQV B(SourceB);

				const UE::Math::TTransform<T> Composed = A * B;
				const UE::Math::TTransform<T> ReferenceComposed = ReferenceA * ReferenceB;

				for (const FVecT& Point : Points)
				{
					ExpectVQVVectorEqual<T>(FString::Printf(TEXT("Composed %s point %s"), *Where, *Point.ToString()), Composed.TransformPosition(Point), ReferenceComposed.TransformPosition(Point), Tol);
				}
			}
		}
	}
} // namespace UE::UAF::Tests
