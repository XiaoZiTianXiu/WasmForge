// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Math/VQSTransform.h"

#include "Misc/DefaultValueHelper.h"

DEFINE_LOG_CATEGORY_STATIC(LogTransformVQS, Log, All);

namespace UE::UAF
{
	template<> const FVQSTransformf FVQSTransformf::Identity(FQuat4f(0.0f, 0.0f, 0.0f, 1.0f), FVector3f(0.0f), 1.0f);
	template<> const FVQSTransformd FVQSTransformd::Identity(FQuat4d(0.0, 0.0, 0.0, 1.0), FVector3d(0.0), 1.0);
	template<> const FVQSTransformf FVQSTransformf::AdditiveIdentity(FQuat4f(0.0f, 0.0f, 0.0f, 1.0f), FVector3f(0.0f), 0.0f);
	template<> const FVQSTransformd FVQSTransformd::AdditiveIdentity(FQuat4d(0.0, 0.0, 0.0, 1.0), FVector3d(0.0), 0.0);

	template<typename T>
	void TVQSTransform<T>::DebugPrint() const
	{
		UE_LOGF(LogTransformVQS, Log, "%ls", *ToHumanReadableString());
	}

	template<typename T>
	bool TVQSTransform<T>::DebugEqualMatrix(const UE::Math::TMatrix<T>& Matrix) const
	{
		TVQSTransform<T> TestResult(Matrix);
		if (!Equals(TestResult))
		{
			// see now which one isn't equal
			if (!ScaleEquals(TestResult, 0.01f))
			{
				UE_LOGF(LogTransformVQS, Log, "Matrix(S)\t%.9f", TestResult.GetScale());
				UE_LOGF(LogTransformVQS, Log, "VQS(S)\t%.9f", GetScale());
			}

			// see now which one isn't equal
			if (!RotationEquals(TestResult))
			{
				UE_LOGF(LogTransformVQS, Log, "Matrix(R)\t%ls", *TestResult.GetRotation().ToString());
				UE_LOGF(LogTransformVQS, Log, "VQS(R)\t%ls", *GetRotation().ToString());
			}

			// see now which one isn't equal
			if (!TranslationEquals(TestResult, 0.01f))
			{
				UE_LOGF(LogTransformVQS, Log, "Matrix(T)\t%ls", *TestResult.GetTranslation().ToString());
				UE_LOGF(LogTransformVQS, Log, "VQS(T)\t%ls", *GetTranslation().ToString());
			}
			return false;
		}

		return true;
	}

	template<typename T>
	FString TVQSTransform<T>::ToHumanReadableString() const
	{
		UE::Math::TRotator<T> R(GetRotation());
		UE::Math::TVector<T> Tr(GetTranslation());
		T S(GetScale());

		FString Output = FString::Printf(TEXT("Rotation: Pitch %f Yaw %f Roll %f\r\n"), R.Pitch, R.Yaw, R.Roll);
		Output += FString::Printf(TEXT("Translation: %f %f %f\r\n"), Tr.X, Tr.Y, Tr.Z);
		Output += FString::Printf(TEXT("Scale: %f\r\n"), S);

		return Output;
	}

	template<typename T>
	FString TVQSTransform<T>::ToString() const
	{
		const UE::Math::TRotator<T> R(Rotator());
		const UE::Math::TVector<T> Tr(GetTranslation());
		const T S(GetScale());

		return FString::Printf(TEXT("%f,%f,%f|%f,%f,%f|%f"), Tr.X, Tr.Y, Tr.Z, R.Pitch, R.Yaw, R.Roll, S);
	}

	template<typename T>
	bool TVQSTransform<T>::InitFromString(const FString& Source)
	{
		TArray<FString> ComponentStrings;
		Source.ParseIntoArray(ComponentStrings, TEXT("|"), true);
		const int32 NumComponents = ComponentStrings.Num();
		if (3 != NumComponents)
		{
			return false;
		}

		// Translation
		Vector3Type ParsedTranslation = Vector3Type::ZeroVector;
		if (!FDefaultValueHelper::ParseVector(ComponentStrings[0], ParsedTranslation))
		{
			return false;
		}

		// Rotation
		UE::Math::TRotator<T> ParsedRotation = UE::Math::TRotator<T>::ZeroRotator;
		if (!FDefaultValueHelper::ParseRotator(ComponentStrings[1], ParsedRotation))
		{
			return false;
		}

		// Scale
		double Scale = 1;
		if (!FDefaultValueHelper::ParseDouble(ComponentStrings[2], Scale))
		{
			return false;
		}

		SetComponents(QuatType::MakeFromRotator(ParsedRotation), ParsedTranslation, T(Scale));

		return true;
	}
}

// Instantiate for linker.
template class UE::UAF::TVQSTransform<float>;
template class UE::UAF::TVQSTransform<double>;
