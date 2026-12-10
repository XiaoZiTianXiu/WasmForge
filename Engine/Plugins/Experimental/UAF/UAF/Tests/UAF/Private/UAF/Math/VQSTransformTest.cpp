// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Math/Transform.h"
#include "UAF/Math/VQSTransform.h"

#include <catch2/catch_template_test_macros.hpp>
#include <limits>
#include <type_traits>

// ---------------------------------------------------------------------------
// TVQSTransform unit tests
//
// TVQSTransform packs a quaternion rotation, a translation and a *single
// scalar* scale. Its observable behavior is therefore meant to match two
// well-tested reference types:
//   * UE::Math::TTransform<T> with a *uniform* Scale3D = (S,S,S)
//   * UE::Math::TMatrix<T> (the affine matrix the transform expands to)
//
// These tests cross-validate every operation against one or both of those
// references for both the float and double specializations, which is the
// strongest correctness signal available without re-deriving the math here.
// ---------------------------------------------------------------------------

namespace UE::UAF::Tests
{
	namespace
	{
		// Float accumulates noticeably more error than double across chained
		// rotations/compositions, so the comparison tolerance is type dependent.
		template<typename T>
		constexpr T VQSTolerance()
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

		// Round-tripping through ToString()/InitFromString() loses precision via
		// the quaternion <-> rotator conversion and %f formatting, so it needs a
		// looser tolerance than direct numeric comparisons.
		template<typename T>
		constexpr T VQSStringTolerance()
		{
			if constexpr (std::is_same_v<T, float>)
			{
				return T(1.e-1);
			}
			else
			{
				return T(1.e-3);
			}
		}

		template<typename T>
		struct FVQSSample
		{
			UE::Math::TRotator<T> Rotator;
			UE::Math::TVector<T> Translation;
			T Scale;
		};

		// A spread of rotations, translations and scales (including a negative,
		// determinant-flipping scale) exercised by most of the cases below.
		template<typename T>
		TArray<FVQSSample<T>> MakeSamples()
		{
			using FRot = UE::Math::TRotator<T>;
			using FVec = UE::Math::TVector<T>;

			TArray<FVQSSample<T>> Samples;
			Samples.Add({ FRot(0, 0, 0),       FVec(0, 0, 0),     T(1) });
			Samples.Add({ FRot(0, 0, 0),       FVec(10, -20, 30), T(1) });
			Samples.Add({ FRot(30, 45, 60),    FVec(0, 0, 0),     T(1) });
			Samples.Add({ FRot(0, 90, 0),      FVec(5, 5, 5),     T(1) });
			Samples.Add({ FRot(15, 25, 35),    FVec(1, 2, 3),     T(2) });
			Samples.Add({ FRot(-20, 140, 75),  FVec(-7, 8, -9),   T(0.5) });
			Samples.Add({ FRot(10, 20, 30),    FVec(4, 5, 6),     T(-1.5) });
			return Samples;
		}

		template<typename T>
		TVQSTransform<T> MakeVQS(const FVQSSample<T>& Sample)
		{
			return TVQSTransform<T>(UE::Math::TQuat<T>::MakeFromRotator(Sample.Rotator), Sample.Translation, Sample.Scale);
		}

		// Equivalent TTransform with a *uniform* scale - the reference for the QST math.
		template<typename T>
		UE::Math::TTransform<T> MakeXform(const FVQSSample<T>& Sample)
		{
			return UE::Math::TTransform<T>(UE::Math::TQuat<T>::MakeFromRotator(Sample.Rotator), Sample.Translation, UE::Math::TVector<T>(Sample.Scale));
		}

		template<typename T>
		TArray<UE::Math::TVector<T>> MakeTestPoints()
		{
			using FVec = UE::Math::TVector<T>;
			return { FVec(0, 0, 0), FVec(1, 0, 0), FVec(0, 1, 0), FVec(0, 0, 1), FVec(1, 2, 3), FVec(-4, 5, -6), FVec(100, -50, 25) };
		}

		template<typename T>
		void ExpectVectorEqual(const FString& Label, const UE::Math::TVector<T>& Got, const UE::Math::TVector<T>& Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Got.ToString(), *Expected.ToString()), Got.Equals(Expected, Tolerance));
		}

		template<typename T>
		void ExpectScalarEqual(const FString& Label, T Got, T Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %f, expected %f"), *Label, (double)Got, (double)Expected), FMath::Abs(Got - Expected) <= Tolerance);
		}

		template<typename T>
		void ExpectMatrixEqual(const FString& Label, const UE::Math::TMatrix<T>& Got, const UE::Math::TMatrix<T>& Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s:\n got %s\n expected %s"), *Label, *Got.ToString(), *Expected.ToString()), Got.Equals(Expected, Tolerance));
		}

		// A quaternion and its negation represent the same rotation, so this is the
		// correct comparison when validating rotational results.
		template<typename T>
		bool QuatsRotationallyEqual(const UE::Math::TQuat<T>& A, const UE::Math::TQuat<T>& B, T Tolerance)
		{
			const bool bSameSign = FMath::Abs(A.X - B.X) <= Tolerance && FMath::Abs(A.Y - B.Y) <= Tolerance && FMath::Abs(A.Z - B.Z) <= Tolerance && FMath::Abs(A.W - B.W) <= Tolerance;
			const bool bFlippedSign = FMath::Abs(A.X + B.X) <= Tolerance && FMath::Abs(A.Y + B.Y) <= Tolerance && FMath::Abs(A.Z + B.Z) <= Tolerance && FMath::Abs(A.W + B.W) <= Tolerance;
			return bSameSign || bFlippedSign;
		}

		template<typename T>
		void ExpectQuatRotationEqual(const FString& Label, const UE::Math::TQuat<T>& Got, const UE::Math::TQuat<T>& Expected, T Tolerance)
		{
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Got.ToString(), *Expected.ToString()), QuatsRotationallyEqual(Got, Expected, Tolerance));
		}

		// Exact (sign-sensitive) quaternion comparison - used for blend operators
		// where the rotation component is treated as a raw 4-vector, not a rotation.
		template<typename T>
		void ExpectQuatComponentsEqual(const FString& Label, const UE::Math::TQuat<T>& Got, const UE::Math::TQuat<T>& Expected, T Tolerance)
		{
			const bool bEqual = FMath::Abs(Got.X - Expected.X) <= Tolerance && FMath::Abs(Got.Y - Expected.Y) <= Tolerance && FMath::Abs(Got.Z - Expected.Z) <= Tolerance && FMath::Abs(Got.W - Expected.W) <= Tolerance;
			CHECK_MESSAGE(*FString::Printf(TEXT("%s: got %s, expected %s"), *Label, *Got.ToString(), *Expected.ToString()), bEqual);
		}
	} // namespace

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.Construction", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;
		const T Tol = VQSTolerance<T>();

		SECTION("Default constructor equals the identity transform")
		{
			const FVQS Default;
			CHECK(Default.Equals(FVQS::Identity, Tol));
			ExpectQuatComponentsEqual<T>(TEXT("Identity rotation"), Default.GetRotation(), FQuatT::Identity, Tol);
			ExpectVectorEqual<T>(TEXT("Identity translation"), Default.GetTranslation(), FVecT::ZeroVector, Tol);
			ExpectScalarEqual<T>(TEXT("Identity scale"), Default.GetScale(), T(1), Tol);
			CHECK(Default.IsRotationNormalized());
			CHECK(Default.IsValid());
		}

		SECTION("AdditiveIdentity is the identity with zero scale")
		{
			ExpectScalarEqual<T>(TEXT("Additive identity scale"), FVQS::AdditiveIdentity.GetScale(), T(0), Tol);
			ExpectVectorEqual<T>(TEXT("Additive identity translation"), FVQS::AdditiveIdentity.GetTranslation(), FVecT::ZeroVector, Tol);
		}

		SECTION("Component constructors initialize the expected fields")
		{
			const FQuatT Rotation = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(20, 40, 60));
			const FVecT Translation(11, 22, 33);

			// Translation-only constructor leaves rotation at identity and scale at 1.
			const FVQS FromTranslation(Translation);
			ExpectVectorEqual<T>(TEXT("Translation ctor translation"), FromTranslation.GetTranslation(), Translation, Tol);
			ExpectQuatRotationEqual<T>(TEXT("Translation ctor rotation"), FromTranslation.GetRotation(), FQuatT::Identity, Tol);
			ExpectScalarEqual<T>(TEXT("Translation ctor scale"), FromTranslation.GetScale(), T(1), Tol);

			// Rotation-only constructor leaves translation at zero and scale at 1.
			const FVQS FromRotation(Rotation);
			ExpectQuatRotationEqual<T>(TEXT("Rotation ctor rotation"), FromRotation.GetRotation(), Rotation, Tol);
			ExpectVectorEqual<T>(TEXT("Rotation ctor translation"), FromRotation.GetTranslation(), FVecT::ZeroVector, Tol);
			ExpectScalarEqual<T>(TEXT("Rotation ctor scale"), FromRotation.GetScale(), T(1), Tol);

			// Full constructor.
			const FVQS Full(Rotation, Translation, T(2.5));
			ExpectQuatRotationEqual<T>(TEXT("Full ctor rotation"), Full.GetRotation(), Rotation, Tol);
			ExpectVectorEqual<T>(TEXT("Full ctor translation"), Full.GetTranslation(), Translation, Tol);
			ExpectScalarEqual<T>(TEXT("Full ctor scale"), Full.GetScale(), T(2.5), Tol);
		}

		SECTION("SetIdentity and SetAdditiveIdentity reset the components")
		{
			FVQS Transform(FQuatT::MakeFromRotator(UE::Math::TRotator<T>(10, 20, 30)), FVecT(1, 2, 3), T(4));

			Transform.SetIdentity();
			CHECK(Transform.Equals(FVQS::Identity, Tol));

			Transform.SetAdditiveIdentity();
			ExpectScalarEqual<T>(TEXT("SetAdditiveIdentity scale"), Transform.GetScale(), T(0), Tol);
			ExpectVectorEqual<T>(TEXT("SetAdditiveIdentity translation"), Transform.GetTranslation(), FVecT::ZeroVector, Tol);
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.CoercionFromFTransform", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FVecT = UE::Math::TVector<T>;

		const T Tol = VQSTolerance<T>();

		// A float source only carries float precision, even when coercing into the
		// double specialization, so that path needs the float tolerance.
		const T FloatSourceTol = (T)VQSTolerance<float>();

		const TArray<FVecT> Points = MakeTestPoints<T>();

		// There is one non-template overload per source precision so that either
		// FTransform precision can feed either TVQSTransform specialization.
		static_assert(std::is_constructible_v<FVQS, FTransform3f>, "TVQSTransform must be constructible from a float FTransform.");
		static_assert(std::is_constructible_v<FVQS, FTransform3d>, "TVQSTransform must be constructible from a double FTransform.");

		// The coercion is lossy - an FTransform can hold non-uniform scale that
		// TVQSTransform cannot represent - so it must never happen implicitly.
		static_assert(!std::is_convertible_v<FTransform3f, FVQS>, "Coercion from a float FTransform must be explicit.");
		static_assert(!std::is_convertible_v<FTransform3d, FVQS>, "Coercion from a double FTransform must be explicit.");

		SECTION("Coercing a uniform-scale FTransform preserves every component")
		{
			int32 Index = 0;
			for (const FVQSSample<T>& Sample : MakeSamples<T>())
			{
				const FString Where = FString::Printf(TEXT("sample %d"), Index);
				const UE::Math::TTransform<T> Reference = MakeXform<T>(Sample);
				const FVQS Expected = MakeVQS<T>(Sample);

				// The same transform expressed in each of the two source precisions.
				const FTransform3f SourceFloat(Reference);
				const FTransform3d SourceDouble(Reference);

				const auto CheckCoerced = [&](const TCHAR* Label, const FVQS& Coerced, T Tolerance)
				{
					ExpectQuatRotationEqual<T>(FString::Printf(TEXT("%s rotation %s"), Label, *Where), Coerced.GetRotation(), Expected.GetRotation(), Tolerance);
					ExpectVectorEqual<T>(FString::Printf(TEXT("%s translation %s"), Label, *Where), Coerced.GetTranslation(), Expected.GetTranslation(), Tolerance);

					// TVQSTransform keeps a single scalar scale, taken from Scale3D.X.
					ExpectScalarEqual<T>(FString::Printf(TEXT("%s scale %s"), Label, *Where), Coerced.GetScale(), Sample.Scale, Tolerance);

					// Behavioral equivalence with the source is the guarantee that matters.
					ExpectMatrixEqual<T>(FString::Printf(TEXT("%s ToMatrix %s"), Label, *Where), Coerced.ToMatrix(), Reference.ToMatrixWithScale(), Tolerance);
					for (const FVecT& Point : Points)
					{
						ExpectVectorEqual<T>(FString::Printf(TEXT("%s TransformPosition %s point %s"), Label, *Where, *Point.ToString()), Coerced.TransformPosition(Point), Reference.TransformPosition(Point), Tolerance);
						ExpectVectorEqual<T>(FString::Printf(TEXT("%s TransformVector %s point %s"), Label, *Where, *Point.ToString()), Coerced.TransformVector(Point), Reference.TransformVector(Point), Tolerance);
					}
				};

				CheckCoerced(TEXT("FTransform3f coercion"), FVQS(SourceFloat), FloatSourceTol);
				CheckCoerced(TEXT("FTransform3d coercion"), FVQS(SourceDouble), Tol);
				++Index;
			}
		}

		SECTION("The scalar scale is taken from the X component of Scale3D")
		{
			// A scale that is non-uniform but still within FVector::IsUniform's
			// tolerance stays under the constructor's ensure while pinning down
			// *which* component the truncation keeps. Only the double source can
			// resolve a difference this small; the float source is along for the ride.
			const double NearlyUniformDelta = 3.e-5;
			const FTransform3d SourceDouble(FQuat4d::Identity, FVector3d(1, 2, 3), FVector3d(2.0, 2.0 + NearlyUniformDelta, 2.0 - NearlyUniformDelta));
			REQUIRE(SourceDouble.GetScale3D().IsUniform());

			const FTransform3f SourceFloat(SourceDouble);

			ExpectScalarEqual<T>(TEXT("FTransform3d truncated scale"), FVQS(SourceDouble).GetScale(), T(2), Tol);
			ExpectScalarEqual<T>(TEXT("FTransform3f truncated scale"), FVQS(SourceFloat).GetScale(), T(2), FloatSourceTol);
		}

		SECTION("Coercing the identity FTransform yields the identity")
		{
			CHECK(FVQS(FTransform3f::Identity).Equals(FVQS::Identity, Tol));
			CHECK(FVQS(FTransform3d::Identity).Equals(FVQS::Identity, Tol));
		}

		SECTION("A coerced transform is valid and NaN-free")
		{
			const UE::Math::TTransform<T> Reference = MakeXform<T>(MakeSamples<T>()[4]);
			const FTransform3f SourceFloat(Reference);
			const FTransform3d SourceDouble(Reference);

			const FVQS FromFloat(SourceFloat);
			CHECK_FALSE(FromFloat.ContainsNaN());
			CHECK(FromFloat.IsValid());

			const FVQS FromDouble(SourceDouble);
			CHECK_FALSE(FromDouble.ContainsNaN());
			CHECK(FromDouble.IsValid());
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.Accessors", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;
		const T Tol = VQSTolerance<T>();

		const FQuatT Rotation = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(15, 35, 55));
		const FVecT Translation(7, -8, 9);

		SECTION("Individual setters round-trip through getters")
		{
			FVQS Transform;
			Transform.SetRotation(Rotation);
			Transform.SetTranslation(Translation);
			Transform.SetScale(T(3));

			ExpectQuatRotationEqual<T>(TEXT("SetRotation"), Transform.GetRotation(), Rotation, Tol);
			ExpectVectorEqual<T>(TEXT("SetTranslation"), Transform.GetTranslation(), Translation, Tol);
			ExpectScalarEqual<T>(TEXT("SetScale"), Transform.GetScale(), T(3), Tol);

			// SetLocation / GetLocation are aliases for the translation component.
			Transform.SetLocation(FVecT(1, 1, 1));
			ExpectVectorEqual<T>(TEXT("GetLocation"), Transform.GetLocation(), FVecT(1, 1, 1), Tol);
		}

		SECTION("SetComponents writes all three components at once")
		{
			FVQS Transform;
			Transform.SetComponents(Rotation, Translation, T(2));
			ExpectQuatRotationEqual<T>(TEXT("SetComponents rotation"), Transform.GetRotation(), Rotation, Tol);
			ExpectVectorEqual<T>(TEXT("SetComponents translation"), Transform.GetTranslation(), Translation, Tol);
			ExpectScalarEqual<T>(TEXT("SetComponents scale"), Transform.GetScale(), T(2), Tol);
		}

		SECTION("Copy helpers copy only the named components")
		{
			const FVQS Source(Rotation, Translation, T(5));
			FVQS Dest;

			Dest.CopyRotation(Source);
			ExpectQuatRotationEqual<T>(TEXT("CopyRotation"), Dest.GetRotation(), Rotation, Tol);
			ExpectScalarEqual<T>(TEXT("CopyRotation leaves scale"), Dest.GetScale(), T(1), Tol);

			Dest = FVQS::Identity;
			Dest.CopyTranslation(Source);
			ExpectVectorEqual<T>(TEXT("CopyTranslation"), Dest.GetTranslation(), Translation, Tol);

			Dest = FVQS::Identity;
			Dest.CopyScale(Source);
			ExpectScalarEqual<T>(TEXT("CopyScale"), Dest.GetScale(), T(5), Tol);

			Dest = FVQS::Identity;
			Dest.CopyRotationAndScale(Source);
			ExpectQuatRotationEqual<T>(TEXT("CopyRotationAndScale rotation"), Dest.GetRotation(), Rotation, Tol);
			ExpectScalarEqual<T>(TEXT("CopyRotationAndScale scale"), Dest.GetScale(), T(5), Tol);
			ExpectVectorEqual<T>(TEXT("CopyRotationAndScale leaves translation"), Dest.GetTranslation(), FVecT::ZeroVector, Tol);

			Dest = FVQS::Identity;
			Dest.CopyTranslationAndScale(Source);
			ExpectVectorEqual<T>(TEXT("CopyTranslationAndScale translation"), Dest.GetTranslation(), Translation, Tol);
			ExpectScalarEqual<T>(TEXT("CopyTranslationAndScale scale"), Dest.GetScale(), T(5), Tol);
		}

		SECTION("Scale mutators")
		{
			FVQS Transform(Rotation, Translation, T(2));

			FVQS Removed = Transform;
			Removed.RemoveScaling();
			ExpectScalarEqual<T>(TEXT("RemoveScaling resets to 1"), Removed.GetScale(), T(1), Tol);

			FVQS Multiplied = Transform;
			Multiplied.MultiplyScale(T(3));
			ExpectScalarEqual<T>(TEXT("MultiplyScale"), Multiplied.GetScale(), T(6), Tol);

			const FVQS Scaled = Transform.GetScaled(T(4));
			ExpectScalarEqual<T>(TEXT("GetScaled multiplies scale"), Scaled.GetScale(), T(8), Tol);
			// GetScaled must not mutate the source.
			ExpectScalarEqual<T>(TEXT("GetScaled is non-mutating"), Transform.GetScale(), T(2), Tol);

			FVQS ScaledTranslation = Transform;
			ScaledTranslation.ScaleTranslation(T(10));
			ExpectVectorEqual<T>(TEXT("ScaleTranslation"), ScaledTranslation.GetTranslation(), Translation * T(10), Tol);
			ExpectScalarEqual<T>(TEXT("ScaleTranslation leaves scale"), ScaledTranslation.GetScale(), T(2), Tol);
		}

		SECTION("Translation mutators and static translation helpers")
		{
			FVQS Transform(Rotation, Translation, T(2));

			Transform.AddToTranslation(FVecT(1, 2, 3));
			ExpectVectorEqual<T>(TEXT("AddToTranslation"), Transform.GetTranslation(), Translation + FVecT(1, 2, 3), Tol);

			const FVQS A(FQuatT::Identity, FVecT(1, 2, 3), T(1));
			const FVQS B(FQuatT::Identity, FVecT(10, 20, 30), T(1));
			ExpectVectorEqual<T>(TEXT("AddTranslations"), FVQS::AddTranslations(A, B), FVecT(11, 22, 33), Tol);
			ExpectVectorEqual<T>(TEXT("SubtractTranslations"), FVQS::SubtractTranslations(B, A), FVecT(9, 18, 27), Tol);
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.ToMatrixMatchesTTransform", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		const T Tol = VQSTolerance<T>();

		// The expanded affine matrix must match the equivalent uniform-scale
		// TTransform's matrix, which is the "behaves like TMatrix" guarantee.
		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const UE::Math::TTransform<T> Xform = MakeXform<T>(Sample);

			ExpectMatrixEqual<T>(FString::Printf(TEXT("ToMatrix sample %d"), Index), Vqs.ToMatrix(), Xform.ToMatrixWithScale(), Tol);

			// Reconstructing the transform from its own matrix must reproduce it.
			// Skipped for negative scale: a uniform negative scale and a positive
			// scale plus a 180-degree rotation produce the same matrix, so the
			// SetFromMatrix round-trip legitimately recovers a different (R,S) pair.
			if (Sample.Scale > 0)
			{
				CHECK_MESSAGE(*FString::Printf(TEXT("DebugEqualMatrix sample %d"), Index), Vqs.DebugEqualMatrix(Vqs.ToMatrix()));
			}
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.TransformsPointsLikeTTransformAndMatrix", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		const T Tol = VQSTolerance<T>();
		const TArray<UE::Math::TVector<T>> Points = MakeTestPoints<T>();

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const UE::Math::TTransform<T> Xform = MakeXform<T>(Sample);
			const UE::Math::TMatrix<T> Matrix = Xform.ToMatrixWithScale();

			for (const UE::Math::TVector<T>& Point : Points)
			{
				const FString Where = FString::Printf(TEXT("sample %d point %s"), Index, *Point.ToString());

				// TransformPosition must agree with both references. The TMatrix
				// transforms return a homogeneous TVector4, so drop W explicitly.
				ExpectVectorEqual<T>(FString::Printf(TEXT("TransformPosition vs TTransform %s"), *Where), Vqs.TransformPosition(Point), Xform.TransformPosition(Point), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("TransformPosition vs TMatrix %s"), *Where), Vqs.TransformPosition(Point), UE::Math::TVector<T>(Matrix.TransformPosition(Point)), Tol);

				// TransformVector applies rotation and scale but not translation.
				ExpectVectorEqual<T>(FString::Printf(TEXT("TransformVector vs TTransform %s"), *Where), Vqs.TransformVector(Point), Xform.TransformVector(Point), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("TransformVector vs TMatrix %s"), *Where), Vqs.TransformVector(Point), UE::Math::TVector<T>(Matrix.TransformVector(Point)), Tol);

				// Inverse direction.
				ExpectVectorEqual<T>(FString::Printf(TEXT("InverseTransformPosition %s"), *Where), Vqs.InverseTransformPosition(Point), Xform.InverseTransformPosition(Point), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("InverseTransformVector %s"), *Where), Vqs.InverseTransformVector(Point), Xform.InverseTransformVector(Point), Tol);
			}
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.TransformsFVector4LikeTTransform", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVec4 = UE::Math::TVector4<T>;
		const T Tol = VQSTolerance<T>();

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const UE::Math::TTransform<T> Xform = MakeXform<T>(Sample);

			// W=1 transforms as a position, W=0 transforms as a direction.
			const FVec4 Position(2, -3, 4, 1);
			const FVec4 Direction(2, -3, 4, 0);

			const FVec4 GotPosition = Vqs.TransformFVector4(Position);
			const FVec4 ExpectedPosition = Xform.TransformFVector4(Position);
			CHECK_MESSAGE(*FString::Printf(TEXT("TransformFVector4 (W=1) sample %d: got %s, expected %s"), Index, *GotPosition.ToString(), *ExpectedPosition.ToString()), GotPosition.Equals(ExpectedPosition, Tol));

			const FVec4 GotDirection = Vqs.TransformFVector4(Direction);
			const FVec4 ExpectedDirection = Xform.TransformFVector4(Direction);
			CHECK_MESSAGE(*FString::Printf(TEXT("TransformFVector4 (W=0) sample %d: got %s, expected %s"), Index, *GotDirection.ToString(), *ExpectedDirection.ToString()), GotDirection.Equals(ExpectedDirection, Tol));
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.TransformsRotationsLikeTTransform", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FQuatT = UE::Math::TQuat<T>;
		const T Tol = VQSTolerance<T>();

		const FQuatT Query = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(12, 34, 56));

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const UE::Math::TTransform<T> Xform = MakeXform<T>(Sample);

			ExpectQuatRotationEqual<T>(FString::Printf(TEXT("TransformRotation sample %d"), Index), Vqs.TransformRotation(Query), Xform.TransformRotation(Query), Tol);
			ExpectQuatRotationEqual<T>(FString::Printf(TEXT("InverseTransformRotation sample %d"), Index), Vqs.InverseTransformRotation(Query), Xform.InverseTransformRotation(Query), Tol);
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.CompositionMatchesTTransformAndMatrix", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();
		const TArray<UE::Math::TVector<T>> Points = MakeTestPoints<T>();

		// Compose a representative subset of pairs.
		const int32 PairIndices[][2] = { {2, 3}, {3, 4}, {4, 5}, {5, 6}, {1, 2} };

		for (const auto& Pair : PairIndices)
		{
			const TVQSTransform<T> A = MakeVQS<T>(Samples[Pair[0]]);
			const TVQSTransform<T> B = MakeVQS<T>(Samples[Pair[1]]);
			const UE::Math::TTransform<T> XformA = MakeXform<T>(Samples[Pair[0]]);
			const UE::Math::TTransform<T> XformB = MakeXform<T>(Samples[Pair[1]]);

			const TVQSTransform<T> Composed = A * B;
			const UE::Math::TTransform<T> XformComposed = XformA * XformB;
			const FString Where = FString::Printf(TEXT("pair (%d,%d)"), Pair[0], Pair[1]);

			// The composed matrix must equal the product of the operand matrices.
			ExpectMatrixEqual<T>(FString::Printf(TEXT("Composed matrix %s"), *Where), Composed.ToMatrix(), A.ToMatrix() * B.ToMatrix(), Tol);

			for (const UE::Math::TVector<T>& Point : Points)
			{
				// Composition agrees with the TTransform reference...
				ExpectVectorEqual<T>(FString::Printf(TEXT("Composed vs TTransform %s point %s"), *Where, *Point.ToString()), Composed.TransformPosition(Point), XformComposed.TransformPosition(Point), Tol);
				// ...and (A*B) applied to P equals B applied to (A applied to P).
				ExpectVectorEqual<T>(FString::Printf(TEXT("Composition order %s point %s"), *Where, *Point.ToString()), Composed.TransformPosition(Point), B.TransformPosition(A.TransformPosition(Point)), Tol);
			}

			// operator*= matches operator*.
			TVQSTransform<T> InPlace = A;
			InPlace *= B;
			CHECK_MESSAGE(*FString::Printf(TEXT("operator*= %s"), *Where), InPlace.Equals(Composed, Tol));

			// Static Multiply matches operator*.
			TVQSTransform<T> StaticResult;
			TVQSTransform<T>::Multiply(&StaticResult, &A, &B);
			CHECK_MESSAGE(*FString::Printf(TEXT("static Multiply %s"), *Where), StaticResult.Equals(Composed, Tol));
		}

		SECTION("Multiplying by a quaternion concatenates a pure rotation")
		{
			using FQuatT = UE::Math::TQuat<T>;
			const TVQSTransform<T> A = MakeVQS<T>(Samples[4]);
			const FQuatT Q = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(0, 90, 0));

			const TVQSTransform<T> ViaQuat = A * Q;
			const TVQSTransform<T> ViaTransform = A * TVQSTransform<T>(Q);
			CHECK(ViaQuat.Equals(ViaTransform, Tol));
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.Inverse", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		const T Tol = VQSTolerance<T>();
		const TArray<UE::Math::TVector<T>> Points = MakeTestPoints<T>();

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const TVQSTransform<T> Inverse = Vqs.Inverse();
			const FString Where = FString::Printf(TEXT("sample %d"), Index);

			// Transform composed with its inverse is the identity (both orders).
			CHECK_MESSAGE(*FString::Printf(TEXT("A * Inverse == Identity %s"), *Where), (Vqs * Inverse).Equals(TVQSTransform<T>::Identity, Tol));
			CHECK_MESSAGE(*FString::Printf(TEXT("Inverse * A == Identity %s"), *Where), (Inverse * Vqs).Equals(TVQSTransform<T>::Identity, Tol));

			// Inverse undoes a point transform.
			for (const UE::Math::TVector<T>& Point : Points)
			{
				ExpectVectorEqual<T>(FString::Printf(TEXT("Inverse round-trip %s point %s"), *Where, *Point.ToString()), Inverse.TransformPosition(Vqs.TransformPosition(Point)), Point, Tol);
			}

			// ToInverseMatrix matches the inverse of ToMatrix.
			ExpectMatrixEqual<T>(FString::Printf(TEXT("ToInverseMatrix %s"), *Where), Vqs.ToInverseMatrix(), Vqs.ToMatrix().Inverse(), Tol);
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.BlendOperators", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		const T Tol = VQSTolerance<T>();

		// The blend operators treat the transform as a raw register pair (rotation
		// is NOT renormalized); they must match TTransform's equivalent operators,
		// which animation blending relies on.
		const FVQSSample<T> SampleA = MakeSamples<T>()[4];
		const FVQSSample<T> SampleB = MakeSamples<T>()[5];

		const FVQS A = MakeVQS<T>(SampleA);
		const FVQS B = MakeVQS<T>(SampleB);
		const UE::Math::TTransform<T> XformA = MakeXform<T>(SampleA);
		const UE::Math::TTransform<T> XformB = MakeXform<T>(SampleB);

		SECTION("operator+ adds components without renormalizing rotation")
		{
			const FVQS Sum = A + B;
			const UE::Math::TTransform<T> XformSum = XformA + XformB;

			ExpectQuatComponentsEqual<T>(TEXT("operator+ rotation"), Sum.GetRotation(), XformSum.GetRotation(), Tol);
			ExpectVectorEqual<T>(TEXT("operator+ translation"), Sum.GetTranslation(), XformSum.GetTranslation(), Tol);
			ExpectScalarEqual<T>(TEXT("operator+ scale"), Sum.GetScale(), XformSum.GetScale3D().X, Tol);

			FVQS InPlace = A;
			InPlace += B;
			CHECK(InPlace.Equals(Sum, Tol));
		}

		SECTION("operator* by a scalar weight scales every component")
		{
			const ScalarRegister Weight(0.25f);
			const FVQS Scaled = A * Weight;
			const UE::Math::TTransform<T> XformScaled = XformA * Weight;

			ExpectQuatComponentsEqual<T>(TEXT("operator* rotation"), Scaled.GetRotation(), XformScaled.GetRotation(), Tol);
			ExpectVectorEqual<T>(TEXT("operator* translation"), Scaled.GetTranslation(), XformScaled.GetTranslation(), Tol);
			ExpectScalarEqual<T>(TEXT("operator* scale"), Scaled.GetScale(), XformScaled.GetScale3D().X, Tol);

			FVQS InPlace = A;
			InPlace *= Weight;
			CHECK(InPlace.Equals(Scaled, Tol));
		}

		SECTION("A weighted blend matches the accumulate idiom on TTransform")
		{
			const ScalarRegister Weight(0.25f);
			const FVQS Blended = A + (B * Weight);
			const UE::Math::TTransform<T> XformBlended = XformA + (XformB * Weight);

			ExpectQuatComponentsEqual<T>(TEXT("blend rotation"), Blended.GetRotation(), XformBlended.GetRotation(), Tol);
			ExpectVectorEqual<T>(TEXT("blend translation"), Blended.GetTranslation(), XformBlended.GetTranslation(), Tol);
			ExpectScalarEqual<T>(TEXT("blend scale"), Blended.GetScale(), XformBlended.GetScale3D().X, Tol);
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.Equality", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;

		const FQuatT Rotation = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(25, 50, 75));
		const FVecT Translation(3, 6, 9);
		const FVQS Base(Rotation, Translation, T(2));

		SECTION("A transform equals an identical copy across every axis")
		{
			const FVQS Copy = Base;
			CHECK(Base.Equals(Copy));
			CHECK(Base.RotationEquals(Copy));
			CHECK(Base.TranslationEquals(Copy));
			CHECK(Base.ScaleEquals(Copy));
			CHECK(FVQS::AreRotationsEqual(Base, Copy));
			CHECK(FVQS::AreTranslationsEqual(Base, Copy));
			CHECK(FVQS::AreScalesEqual(Base, Copy));
			CHECK(Base.Identical(&Copy, 0));
		}

		SECTION("Each differing component is detected independently")
		{
			FVQS DifferentRotation = Base;
			DifferentRotation.SetRotation(FQuatT::MakeFromRotator(UE::Math::TRotator<T>(0, 0, 0)));
			CHECK_FALSE(Base.RotationEquals(DifferentRotation));
			CHECK(Base.TranslationEquals(DifferentRotation));
			CHECK(Base.ScaleEquals(DifferentRotation));
			CHECK_FALSE(Base.Equals(DifferentRotation));

			FVQS DifferentTranslation = Base;
			DifferentTranslation.SetTranslation(Translation + FVecT(1, 0, 0));
			CHECK_FALSE(Base.TranslationEquals(DifferentTranslation));
			CHECK(Base.RotationEquals(DifferentTranslation));
			CHECK_FALSE(Base.Equals(DifferentTranslation));

			FVQS DifferentScale = Base;
			DifferentScale.SetScale(T(5));
			CHECK_FALSE(Base.ScaleEquals(DifferentScale));
			CHECK_FALSE(Base.Equals(DifferentScale));
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.AxesAndMisc", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVecT = UE::Math::TVector<T>;
		const T Tol = VQSTolerance<T>();

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);
			const UE::Math::TMatrix<T> Matrix = MakeXform<T>(Sample).ToMatrixWithScale();
			const FString Where = FString::Printf(TEXT("sample %d"), Index);

			// Scaled axes (rotation + scale) must match the matrix axes.
			ExpectVectorEqual<T>(FString::Printf(TEXT("GetScaledAxis X %s"), *Where), Vqs.GetScaledAxis(EAxis::X), Matrix.GetScaledAxis(EAxis::X), Tol);
			ExpectVectorEqual<T>(FString::Printf(TEXT("GetScaledAxis Y %s"), *Where), Vqs.GetScaledAxis(EAxis::Y), Matrix.GetScaledAxis(EAxis::Y), Tol);
			ExpectVectorEqual<T>(FString::Printf(TEXT("GetScaledAxis Z %s"), *Where), Vqs.GetScaledAxis(EAxis::Z), Matrix.GetScaledAxis(EAxis::Z), Tol);

			// Unit axes (rotation only) must match the matrix's normalized axes.
			// Skipped for negative scale: GetUnitAxis forces the scale to +1 (sign
			// included), whereas normalizing a negatively-scaled matrix column keeps
			// the negative direction, so the two legitimately disagree in sign.
			if (Sample.Scale > 0)
			{
				ExpectVectorEqual<T>(FString::Printf(TEXT("GetUnitAxis X %s"), *Where), Vqs.GetUnitAxis(EAxis::X), Matrix.GetUnitAxis(EAxis::X), Tol);
			}

			ExpectScalarEqual<T>(FString::Printf(TEXT("GetDeterminant %s"), *Where), Vqs.GetDeterminant(), Matrix.Determinant(), Tol);
			++Index;
		}

		SECTION("Rotator round-trips through the quaternion representation")
		{
			const UE::Math::TRotator<T> Source(20, 40, 60);
			const TVQSTransform<T> Vqs(UE::Math::TQuat<T>::MakeFromRotator(Source), FVecT::ZeroVector, T(1));
			const UE::Math::TRotator<T> RoundTripped = Vqs.Rotator();
			CHECK_MESSAGE(*FString::Printf(TEXT("Rotator round-trip: got %s, expected %s"), *RoundTripped.ToString(), *Source.ToString()), RoundTripped.Equals(Source, VQSStringTolerance<T>()));
		}

		SECTION("NormalizeRotation produces a normalized rotation")
		{
			// operator+ leaves the rotation un-normalized; normalizing fixes it.
			TVQSTransform<T> Blended = MakeVQS<T>(MakeSamples<T>()[2]) + MakeVQS<T>(MakeSamples<T>()[3]);
			Blended.NormalizeRotation();
			CHECK(Blended.IsRotationNormalized());
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.Validity", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;

		SECTION("A well-formed transform is valid and NaN-free")
		{
			const FVQS Valid(FQuatT::MakeFromRotator(UE::Math::TRotator<T>(10, 20, 30)), FVecT(1, 2, 3), T(2));
			CHECK_FALSE(Valid.ContainsNaN());
			CHECK(Valid.IsValid());
		}

		SECTION("A NaN translation is detected")
		{
			const FVQS Bad(FQuatT::Identity, FVecT(std::numeric_limits<T>::quiet_NaN(), 0, 0), T(1));
			CHECK(Bad.ContainsNaN());
			CHECK_FALSE(Bad.IsValid());
		}

		SECTION("An un-normalized rotation is invalid")
		{
			FVQS Bad = FVQS::Identity;
			Bad.SetRotation(FQuatT(1, 2, 3, 4));
			CHECK_FALSE(Bad.IsRotationNormalized());
			CHECK_FALSE(Bad.IsValid());
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.StringRoundTrip", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		const T Tol = VQSStringTolerance<T>();
		const TArray<UE::Math::TVector<T>> Points = MakeTestPoints<T>();

		int32 Index = 0;
		for (const FVQSSample<T>& Sample : MakeSamples<T>())
		{
			const TVQSTransform<T> Vqs = MakeVQS<T>(Sample);

			TVQSTransform<T> Parsed;
			const FString Serialized = Vqs.ToString();
			REQUIRE_MESSAGE(*FString::Printf(TEXT("InitFromString failed for sample %d (\"%s\")"), Index, *Serialized), Parsed.InitFromString(Serialized));

			// Verify behavioral equivalence (point transforms) rather than exact
			// components, since the rotator/%f round-trip is lossy.
			for (const UE::Math::TVector<T>& Point : Points)
			{
				ExpectVectorEqual<T>(FString::Printf(TEXT("ToString round-trip sample %d point %s"), Index, *Point.ToString()), Parsed.TransformPosition(Point), Vqs.TransformPosition(Point), Tol);
			}
			++Index;
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.InterpolateFast", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();

		// InterpolateFast is the VQS analog of TTransform::Blend: an n-lerp of the
		// rotation (lerp + renormalize) and a linear lerp of translation and scale.
		// It is validated against TTransform::Blend, which uses the same algorithm,
		// plus the direct linear-interpolation contract for translation and scale.
		const int32 PairIndices[][2] = { {2, 4}, {4, 5}, {4, 6}, {3, 2} };
		const float Weights[] = { 0.25f, 0.5f, 0.75f };

		for (const auto& Pair : PairIndices)
		{
			const FVQS A = MakeVQS<T>(Samples[Pair[0]]);
			const FVQS B = MakeVQS<T>(Samples[Pair[1]]);
			const UE::Math::TTransform<T> XformA = MakeXform<T>(Samples[Pair[0]]);
			const UE::Math::TTransform<T> XformB = MakeXform<T>(Samples[Pair[1]]);

			for (const float Weight : Weights)
			{
				const FString Where = FString::Printf(TEXT("pair (%d,%d) w=%.2f"), Pair[0], Pair[1], Weight);

				FVQS Result;
				Result.InterpolateFast(A, B, Weight);

				// The interpolated rotation must remain normalized.
				CHECK_MESSAGE(*FString::Printf(TEXT("InterpolateFast rotation normalized %s"), *Where), Result.IsRotationNormalized());

				// Translation and scale are exact linear interpolations.
				ExpectVectorEqual<T>(FString::Printf(TEXT("InterpolateFast translation %s"), *Where), Result.GetTranslation(), FMath::Lerp(A.GetTranslation(), B.GetTranslation(), T(Weight)), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("InterpolateFast scale %s"), *Where), Result.GetScale(), FMath::Lerp(A.GetScale(), B.GetScale(), T(Weight)), Tol);

				// The whole result matches the equivalent TTransform::Blend.
				UE::Math::TTransform<T> Expected;
				Expected.Blend(XformA, XformB, Weight);
				ExpectQuatRotationEqual<T>(FString::Printf(TEXT("InterpolateFast rotation vs Blend %s"), *Where), Result.GetRotation(), Expected.GetRotation(), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("InterpolateFast translation vs Blend %s"), *Where), Result.GetTranslation(), Expected.GetTranslation(), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("InterpolateFast scale vs Blend %s"), *Where), Result.GetScale(), Expected.GetScale3D().X, Tol);
			}

			// The endpoints reproduce the inputs.
			FVQS AtZero;
			AtZero.InterpolateFast(A, B, 0.0f);
			CHECK_MESSAGE(*FString::Printf(TEXT("InterpolateFast w=0 equals A pair (%d,%d)"), Pair[0], Pair[1]), AtZero.Equals(A, Tol));

			FVQS AtOne;
			AtOne.InterpolateFast(A, B, 1.0f);
			CHECK_MESSAGE(*FString::Printf(TEXT("InterpolateFast w=1 equals B pair (%d,%d)"), Pair[0], Pair[1]), AtOne.Equals(B, Tol));
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.BlendOverwrite", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();

		// BlendOverwrite(A, w) is the first step of an N-way blend: it overwrites
		// this transform with A scaled by w on every component (the rotation is
		// left un-normalized). It is equivalent to TTransform scaled by w.
		const float Weights[] = { 0.25f, 0.5f, 1.0f };

		for (int32 Index = 2; Index <= 5; ++Index)
		{
			const FVQS A = MakeVQS<T>(Samples[Index]);
			const UE::Math::TTransform<T> XformA = MakeXform<T>(Samples[Index]);

			for (const float Weight : Weights)
			{
				const FString Where = FString::Printf(TEXT("sample %d w=%.2f"), Index, Weight);

				FVQS Result;
				Result.BlendOverwrite(A, T(Weight));

				// Every component is the input scaled by the weight.
				ExpectVectorEqual<T>(FString::Printf(TEXT("BlendOverwrite translation %s"), *Where), Result.GetTranslation(), A.GetTranslation() * T(Weight), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("BlendOverwrite scale %s"), *Where), Result.GetScale(), A.GetScale() * T(Weight), Tol);

				// Matches the equivalent TTransform scaled by the same weight.
				const UE::Math::TTransform<T> Expected = XformA * ScalarRegister(Weight);
				ExpectQuatComponentsEqual<T>(FString::Printf(TEXT("BlendOverwrite rotation %s"), *Where), Result.GetRotation(), Expected.GetRotation(), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("BlendOverwrite translation vs TTransform %s"), *Where), Result.GetTranslation(), Expected.GetTranslation(), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("BlendOverwrite scale vs TTransform %s"), *Where), Result.GetScale(), Expected.GetScale3D().X, Tol);
			}
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.BlendAccumulate", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();

		// BlendAccumulate(A, B, w) is the repeating step of an N-way blend:
		// this = A + B*w, with the rotation accumulated along the shortest path.
		// It mirrors TTransform::AccumulateWithShortestRotation.
		const int32 PairIndices[][2] = { {2, 4}, {4, 5}, {3, 2}, {4, 6} };
		const float Weights[] = { 0.25f, 0.5f };

		for (const auto& Pair : PairIndices)
		{
			const FVQS A = MakeVQS<T>(Samples[Pair[0]]);
			const FVQS B = MakeVQS<T>(Samples[Pair[1]]);

			for (const float Weight : Weights)
			{
				const FString Where = FString::Printf(TEXT("pair (%d,%d) w=%.2f"), Pair[0], Pair[1], Weight);

				FVQS Result;
				Result.BlendAccumulate(A, B, T(Weight));

				// Translation and scale accumulate linearly: A + B*w.
				ExpectVectorEqual<T>(FString::Printf(TEXT("BlendAccumulate translation %s"), *Where), Result.GetTranslation(), A.GetTranslation() + B.GetTranslation() * T(Weight), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("BlendAccumulate scale %s"), *Where), Result.GetScale(), A.GetScale() + B.GetScale() * T(Weight), Tol);

				// The whole result matches TTransform::AccumulateWithShortestRotation.
				UE::Math::TTransform<T> Expected = MakeXform<T>(Samples[Pair[0]]);
				Expected.AccumulateWithShortestRotation(MakeXform<T>(Samples[Pair[1]]), ScalarRegister(Weight));
				ExpectQuatComponentsEqual<T>(FString::Printf(TEXT("BlendAccumulate rotation %s"), *Where), Result.GetRotation(), Expected.GetRotation(), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("BlendAccumulate translation vs TTransform %s"), *Where), Result.GetTranslation(), Expected.GetTranslation(), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("BlendAccumulate scale vs TTransform %s"), *Where), Result.GetScale(), Expected.GetScale3D().X, Tol);
			}
		}

		SECTION("Overwrite + accumulate + normalize reproduces an n-lerp")
		{
			// A complementary-weight 2-way N-blend equals InterpolateFast: the
			// overwrite/accumulate pair produces lerp(A,B,w) before renormalizing.
			const FVQS A = MakeVQS<T>(Samples[2]);
			const FVQS B = MakeVQS<T>(Samples[4]);
			const T Weight = T(0.25);

			FVQS Blend;
			Blend.BlendOverwrite(A, T(1) - Weight);
			Blend.BlendAccumulate(Blend, B, Weight);
			Blend.NormalizeRotation();

			FVQS Expected;
			Expected.InterpolateFast(A, B, Weight);

			CHECK_MESSAGE(TEXT("Overwrite+accumulate+normalize equals InterpolateFast"), Blend.Equals(Expected, Tol));
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.MakeAdditive", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();

		// MakeAdditive(Base, Input) produces the additive delta:
		//   translation = Input - Base
		//   scale       = Input/Base - 1   (ratio-minus-one convention)
		//   rotation    = the delta that, applied back onto Base, yields Input
		// Base scale must be non-zero, so only unit/positive-scale bases are used.
		const int32 PairIndices[][2] = { {2, 4}, {4, 5}, {3, 2}, {4, 3} };

		for (const auto& Pair : PairIndices)
		{
			const FVQS Base = MakeVQS<T>(Samples[Pair[0]]);
			const FVQS Input = MakeVQS<T>(Samples[Pair[1]]);
			const FString Where = FString::Printf(TEXT("pair (%d,%d)"), Pair[0], Pair[1]);

			FVQS Additive;
			Additive.MakeAdditive(Base, Input);

			// Translation is the plain difference.
			ExpectVectorEqual<T>(FString::Printf(TEXT("MakeAdditive translation %s"), *Where), Additive.GetTranslation(), Input.GetTranslation() - Base.GetTranslation(), Tol);

			// Additive scale is stored as the ratio minus one.
			ExpectScalarEqual<T>(FString::Printf(TEXT("MakeAdditive scale %s"), *Where), Additive.GetScale(), Input.GetScale() / Base.GetScale() - T(1), Tol);

			// The delta rotation, applied back onto the base, reproduces the input.
			// (Checked this way to avoid depending on the internal multiply order.)
			FVQS Reapplied;
			Reapplied.ApplyAdditive(Base, Additive, T(1));
			ExpectQuatRotationEqual<T>(FString::Printf(TEXT("MakeAdditive rotation reproduces input %s"), *Where), Reapplied.GetRotation(), Input.GetRotation(), Tol);
		}
	}

	TEMPLATE_TEST_CASE("UAF.Math.VQSTransform.ApplyAdditive", "[UAF][unit][MustPass]", float, double)
	{
		using T = TestType;
		using FVQS = TVQSTransform<T>;
		using FQuatT = UE::Math::TQuat<T>;
		using FVecT = UE::Math::TVector<T>;
		const T Tol = VQSTolerance<T>();
		const TArray<FVQSSample<T>> Samples = MakeSamples<T>();

		SECTION("ApplyAdditive matches TTransform::BlendFromIdentityAndAccumulate")
		{
			// The additive's rotation is a delta, its scale uses the ratio-minus-one
			// convention; ApplyAdditive blends it onto the base from identity by weight.
			const FVQS Base = MakeVQS<T>(Samples[4]);
			const FQuatT AdditiveRotation = FQuatT::MakeFromRotator(UE::Math::TRotator<T>(5, -10, 15));
			const FVecT AdditiveTranslation(2, -3, 4);
			const T AdditiveScale = T(0.3);
			const FVQS Additive(AdditiveRotation, AdditiveTranslation, AdditiveScale);

			const float Weights[] = { 0.0f, 0.25f, 0.5f, 1.0f };
			for (const float Weight : Weights)
			{
				const FString Where = FString::Printf(TEXT("w=%.2f"), Weight);

				FVQS Result;
				Result.ApplyAdditive(Base, Additive, T(Weight));

				// Translation and scale follow the documented formula.
				ExpectVectorEqual<T>(FString::Printf(TEXT("ApplyAdditive translation %s"), *Where), Result.GetTranslation(), Base.GetTranslation() + AdditiveTranslation * T(Weight), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("ApplyAdditive scale %s"), *Where), Result.GetScale(), (T(1) + T(Weight) * AdditiveScale) * Base.GetScale(), Tol);

				// The whole result matches the engine's additive-apply.
				UE::Math::TTransform<T> Expected = MakeXform<T>(Samples[4]);
				const UE::Math::TTransform<T> AdditiveXform(AdditiveRotation, AdditiveTranslation, FVecT(AdditiveScale));
				UE::Math::TTransform<T>::BlendFromIdentityAndAccumulate(Expected, AdditiveXform, ScalarRegister(Weight));
				ExpectQuatRotationEqual<T>(FString::Printf(TEXT("ApplyAdditive rotation %s"), *Where), Result.GetRotation(), Expected.GetRotation(), Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("ApplyAdditive translation vs TTransform %s"), *Where), Result.GetTranslation(), Expected.GetTranslation(), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("ApplyAdditive scale vs TTransform %s"), *Where), Result.GetScale(), Expected.GetScale3D().X, Tol);
			}
		}

		SECTION("Zero weight leaves the base unchanged")
		{
			const FVQS Base = MakeVQS<T>(Samples[5]);
			const FVQS Additive(FQuatT::MakeFromRotator(UE::Math::TRotator<T>(8, 16, 24)), FVecT(3, 3, 3), T(0.5));

			FVQS Result;
			Result.ApplyAdditive(Base, Additive, T(0));
			CHECK(Result.Equals(Base, Tol));
		}

		SECTION("Weight above 1.0 extrapolates the rotation angle, translation, and scale")
		{
			// The linear interpolation from identity does not scale the angle exactly above 1.0, a large angle shows the difference
			const FVQS Base = MakeVQS<T>(Samples[4]);
			const FVecT AdditiveAxis = FVecT(1, 2, 3).GetSafeNormal();
			const T AdditiveAngle = FMath::DegreesToRadians(T(100));
			const FVecT AdditiveTranslation(2, -3, 4);
			const T AdditiveScale = T(0.3);
			const FVQS Additive(FQuatT(AdditiveAxis, AdditiveAngle), AdditiveTranslation, AdditiveScale);

			const float Weights[] = { 1.5f, 3.0f };
			for (const float Weight : Weights)
			{
				const FString Where = FString::Printf(TEXT("w=%.2f"), Weight);

				FVQS Result;
				Result.ApplyAdditive(Base, Additive, T(Weight));

				const FQuatT ExpectedRotation = FQuatT(AdditiveAxis, AdditiveAngle * T(Weight)) * Base.GetRotation();
				ExpectQuatRotationEqual<T>(FString::Printf(TEXT("ApplyAdditive rotation %s"), *Where), Result.GetRotation(), ExpectedRotation, Tol);
				ExpectVectorEqual<T>(FString::Printf(TEXT("ApplyAdditive translation %s"), *Where), Result.GetTranslation(), Base.GetTranslation() + AdditiveTranslation * T(Weight), Tol);
				ExpectScalarEqual<T>(FString::Printf(TEXT("ApplyAdditive scale %s"), *Where), Result.GetScale(), (T(1) + T(Weight) * AdditiveScale) * Base.GetScale(), Tol);
			}
		}

		SECTION("MakeAdditive then ApplyAdditive at full weight reproduces the input")
		{
			// The round-trip ties the two operations together end to end.
			const int32 PairIndices[][2] = { {2, 4}, {4, 5}, {3, 2}, {4, 3} };
			for (const auto& Pair : PairIndices)
			{
				const FVQS Base = MakeVQS<T>(Samples[Pair[0]]);
				const FVQS Input = MakeVQS<T>(Samples[Pair[1]]);

				FVQS Additive;
				Additive.MakeAdditive(Base, Input);

				FVQS Reconstructed;
				Reconstructed.ApplyAdditive(Base, Additive, T(1));

				CHECK_MESSAGE(*FString::Printf(TEXT("Round-trip pair (%d,%d)"), Pair[0], Pair[1]), Reconstructed.Equals(Input, Tol));
			}
		}
	}
} // namespace UE::UAF::Tests
