// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRMathUtils.h"

#include "Math/RotationMatrix.h"

void UE::XRMath::FFrustumTanBounds::Expand(float TanH, float TanV)
{
	if (!FMath::IsFinite(TanH) || !FMath::IsFinite(TanV))
	{
		return;
	}

	if (!bInitialized)
	{
		Left = Right = TanH;
		Down = Up = TanV;
		bInitialized = true;
		return;
	}

	Left = FMath::Min(Left, TanH);
	Right = FMath::Max(Right, TanH);
	Down = FMath::Min(Down, TanV);
	Up = FMath::Max(Up, TanV);
}

bool UE::XRMath::GetTanBoundsFromProjectionMatrix(const FMatrix& ProjectionMatrix, FFrustumTanBounds& OutBounds)
{
	if (FMath::IsNearlyZero(ProjectionMatrix.M[0][0]) || FMath::IsNearlyZero(ProjectionMatrix.M[1][1]))
	{
		return false;
	}

	const float HorizontalRange = 2.0f / ProjectionMatrix.M[0][0];
	const float VerticalRange = 2.0f / ProjectionMatrix.M[1][1];
	const float HorizontalSum = -ProjectionMatrix.M[2][0] * HorizontalRange;
	const float VerticalSum = -ProjectionMatrix.M[2][1] * VerticalRange;

	OutBounds.Left = (HorizontalSum - HorizontalRange) * 0.5f;
	OutBounds.Right = (HorizontalSum + HorizontalRange) * 0.5f;
	OutBounds.Down = (VerticalSum - VerticalRange) * 0.5f;
	OutBounds.Up = (VerticalSum + VerticalRange) * 0.5f;

	OutBounds.bInitialized = FMath::IsFinite(OutBounds.Left) &&
		FMath::IsFinite(OutBounds.Right) &&
		FMath::IsFinite(OutBounds.Down) &&
		FMath::IsFinite(OutBounds.Up);

	return OutBounds.bInitialized;
}

FVector UE::XRMath::MakeEyeSpaceVector(float TanH, float TanV)
{
	return FVector(1.0f, TanH, TanV);
}

bool UE::XRMath::ExpandTanBoundsFromVector(FFrustumTanBounds& InOutBounds, const FVector& Vector)
{
	if (!FMath::IsFinite(Vector.X) || !FMath::IsFinite(Vector.Y) || !FMath::IsFinite(Vector.Z) || Vector.X <= UE_SMALL_NUMBER)
	{
		return false;
	}

	InOutBounds.Expand(Vector.Y / Vector.X, Vector.Z / Vector.X);
	return true;
}

FQuat UE::XRMath::MakeMonoscopicOrientation(const FVector& ForwardSum, const FVector& UpSum)
{
	const FVector Forward = ForwardSum.GetSafeNormal();
	const FVector Up = UpSum - FVector::DotProduct(UpSum, Forward) * Forward;
	return FRotationMatrix::MakeFromXZ(Forward, Up).ToQuat();
}

UE::XRMath::FFrustumTanBounds UE::XRMath::GetLegacyCombinedTanBounds(TConstArrayView<FEyeFrustum> Eyes)
{
	FFrustumTanBounds Bounds;
	Bounds.bInitialized = !Eyes.IsEmpty();
	for (const FEyeFrustum& Eye : Eyes)
	{
		Bounds.Left = FMath::Min(Bounds.Left, Eye.TanLeft);
		Bounds.Right = FMath::Max(Bounds.Right, Eye.TanRight);
		Bounds.Down = FMath::Min(Bounds.Down, Eye.TanDown);
		Bounds.Up = FMath::Max(Bounds.Up, Eye.TanUp);
	}
	return Bounds;
}

UE::XRMath::FMonoscopicView UE::XRMath::ComputeMonoscopicView(TConstArrayView<FEyeFrustum> Eyes)
{
	FMonoscopicView Result;
	if (Eyes.IsEmpty())
	{
		return Result;
	}

	FVector CenterPositionSum = FVector::ZeroVector;
	FVector CenterDirectionSum = FVector::ZeroVector;
	FVector UpDirectionSum = FVector::ZeroVector;

	for (const FEyeFrustum& Eye : Eyes)
	{
		CenterPositionSum += Eye.Position;
		CenterDirectionSum += Eye.Orientation.RotateVector(FVector::ForwardVector).GetSafeNormal();
		UpDirectionSum += Eye.Orientation.RotateVector(FVector::UpVector).GetSafeNormal();
	}

	const FVector MonoCenterPosition = CenterPositionSum / Eyes.Num();
	const FQuat MonoOrientation = MakeMonoscopicOrientation(CenterDirectionSum, UpDirectionSum);
	const FQuat MonoOrientationInverse = MonoOrientation.Inverse();

	auto ExpandBoundsFromEyeCorners = [&MonoOrientationInverse](FFrustumTanBounds& InOutBounds, const FEyeFrustum& Eye)
	{
		ExpandTanBoundsFromVector(InOutBounds, MonoOrientationInverse.RotateVector(Eye.Orientation.RotateVector(MakeEyeSpaceVector(Eye.TanLeft, Eye.TanUp))));
		ExpandTanBoundsFromVector(InOutBounds, MonoOrientationInverse.RotateVector(Eye.Orientation.RotateVector(MakeEyeSpaceVector(Eye.TanRight, Eye.TanUp))));
		ExpandTanBoundsFromVector(InOutBounds, MonoOrientationInverse.RotateVector(Eye.Orientation.RotateVector(MakeEyeSpaceVector(Eye.TanLeft, Eye.TanDown))));
		ExpandTanBoundsFromVector(InOutBounds, MonoOrientationInverse.RotateVector(Eye.Orientation.RotateVector(MakeEyeSpaceVector(Eye.TanRight, Eye.TanDown))));
	};

	FFrustumTanBounds AsymptoticBounds;
	for (const FEyeFrustum& Eye : Eyes)
	{
		ExpandBoundsFromEyeCorners(AsymptoticBounds, Eye);
	}

	if (!AsymptoticBounds.bInitialized)
	{
		Result.Pose = FTransform(MonoOrientation, MonoCenterPosition);
		return Result;
	}

	float BackwardOffset = 0.0f;
	for (const FEyeFrustum& Eye : Eyes)
	{
		const FVector EyeInMonoSpace = MonoOrientationInverse.RotateVector(Eye.Position - MonoCenterPosition);
		float RequiredForwardDistance = UE_SMALL_NUMBER;

		if (EyeInMonoSpace.Y > 0.0f && AsymptoticBounds.Right > UE_SMALL_NUMBER)
		{
			RequiredForwardDistance = FMath::Max(RequiredForwardDistance, EyeInMonoSpace.Y / AsymptoticBounds.Right);
		}
		else if (EyeInMonoSpace.Y < 0.0f && AsymptoticBounds.Left < -UE_SMALL_NUMBER)
		{
			RequiredForwardDistance = FMath::Max(RequiredForwardDistance, EyeInMonoSpace.Y / AsymptoticBounds.Left);
		}

		if (EyeInMonoSpace.Z > 0.0f && AsymptoticBounds.Up > UE_SMALL_NUMBER)
		{
			RequiredForwardDistance = FMath::Max(RequiredForwardDistance, EyeInMonoSpace.Z / AsymptoticBounds.Up);
		}
		else if (EyeInMonoSpace.Z < 0.0f && AsymptoticBounds.Down < -UE_SMALL_NUMBER)
		{
			RequiredForwardDistance = FMath::Max(RequiredForwardDistance, EyeInMonoSpace.Z / AsymptoticBounds.Down);
		}

		BackwardOffset = FMath::Max(BackwardOffset, RequiredForwardDistance - EyeInMonoSpace.X);
	}

	const FVector MonoPosition = MonoCenterPosition - MonoOrientation.RotateVector(FVector(BackwardOffset, 0.0f, 0.0f));
	Result.Pose = FTransform(MonoOrientation, MonoPosition);

	for (const FEyeFrustum& Eye : Eyes)
	{
		ExpandTanBoundsFromVector(Result.TanBounds, MonoOrientationInverse.RotateVector(Eye.Position - MonoPosition));
		ExpandBoundsFromEyeCorners(Result.TanBounds, Eye);
	}

	return Result;
}
