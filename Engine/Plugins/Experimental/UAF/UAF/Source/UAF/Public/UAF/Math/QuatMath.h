// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Quat.h"
#include "Math/VectorRegister.h"

namespace UE::UAF
{
	// Scales the rotation angle of a quaternion by a weight, along the shortest arc
	// Unlike the linear interpolation from identity (e.g. FQuat::FastLerp), the angle scales exactly, so a weight above 1.0 extrapolates correctly
	// The input does not need to be normalized, the result is normalized
	template<typename T>
	[[nodiscard]] UE::Math::TQuat<T> ScaleRotationAngle(const UE::Math::TQuat<T>& Rotation, T Weight)
	{
		UE::Math::TQuat<T> ShortestArcRotation = Rotation.GetNormalized();
		if (ShortestArcRotation.W < T(0))
		{
			// The negated quaternion is the same rotation, along the shortest arc
			ShortestArcRotation = UE::Math::TQuat<T>(-ShortestArcRotation.X, -ShortestArcRotation.Y, -ShortestArcRotation.Z, -ShortestArcRotation.W);
		}

		// The logarithm is half the rotation vector (axis * angle), scaling it scales the angle
		return (ShortestArcRotation.Log() * Weight).Exp();
	}

	// Same as ScaleRotationAngle, on a vector register, for a rotation that is already normalized
	template<typename T>
	[[nodiscard]] TVectorRegisterType<T> VectorScaleRotationAngle(const TVectorRegisterType<T>& Rotation, T Weight)
	{
		using RegisterType = TVectorRegisterType<T>;

		// The negated quaternion is the same rotation, along the shortest arc
		const RegisterType RotationW = VectorReplicate(Rotation, 3);
		const RegisterType ShortestArcRotation = VectorSelect(VectorCompareGE(RotationW, VectorSetFloat1(T(0))), Rotation, VectorNegate(Rotation));

		// The logarithm of a normalized quaternion is Axis * HalfAngle, with Sin(HalfAngle) = |XYZ| and Cos(HalfAngle) = W
		// The arc tangent keeps the half angle accurate near identity, where the arc cosine of W is not
		const RegisterType SinHalfAngle = VectorSqrt(VectorDot3(ShortestArcRotation, ShortestArcRotation));
		const RegisterType HalfAngle = VectorATan2(SinHalfAngle, VectorReplicate(ShortestArcRotation, 3));

		// Scaling the logarithm scales the half angle, the exponential converts it back to a quaternion
		const RegisterType WeightV = VectorSetFloat1(Weight);
		const RegisterType ScaledHalfAngle = VectorMultiply(HalfAngle, WeightV);
		RegisterType SinScaledHalfAngle;
		RegisterType CosScaledHalfAngle;
		VectorSinCos(&SinScaledHalfAngle, &CosScaledHalfAngle, &ScaledHalfAngle);

		// XYZ / Sin(HalfAngle) is the axis
		// Near identity, the axis is undefined and Sin(ScaledHalfAngle) / Sin(HalfAngle) tends to the weight
		const RegisterType SmallNumber = VectorSetFloat1(T(UE_SMALL_NUMBER));
		const RegisterType AxisScale = VectorSelect(
			VectorCompareGE(SinHalfAngle, SmallNumber),
			VectorDivide(SinScaledHalfAngle, VectorMax(SinHalfAngle, SmallNumber)),
			WeightV);

		return VectorMergeVecXYZ_VecW(VectorMultiply(ShortestArcRotation, AxisScale), CosScaledHalfAngle);
	}
}
