// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleView.h"
#include "Async/ParallelFor.h"
#include "Templates/Function.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

// Reciprocal per axis, treating near-zero components as zero to avoid divide-by-zero.
FVector2f SafeInverse(FVector2f InVector)
{
	return FVector2f(
		FMath::IsNearlyZero(InVector.X) ? 0.f : 1.f / InVector.X,
		FMath::IsNearlyZero(InVector.Y) ? 0.f : 1.f / InVector.Y);
}

/** Calls the function with the start and the number of points of each slice of the points. In parallel, the slices run on several threads. */
void ForEachPointSlice(int32 InPointCount, bool bInParallel, TFunctionRef<void(int32 InStart, int32 InCount)> InFunc)
{
	if (!bInParallel)
	{
		InFunc(0, InPointCount);
		return;
	}

	constexpr int32 SliceSize = 16 * 1024;
	const int32 SliceCount = FMath::DivideAndRoundUp(InPointCount, SliceSize);

	ParallelFor(TEXT("UE::Doodle::TransformPoints"), SliceCount, /*MinBatchSize*/1,
		[InPointCount, &InFunc](int32 InSliceIndex)
		{
			const int32 Start = InSliceIndex * SliceSize;
			InFunc(Start, FMath::Min(SliceSize, InPointCount - Start));
		});
}

/** Maps each point through the given function. Both views must have the same number of points, and can be the same points. */
template<typename InTransformPointType>
void TransformEachPoint(TArrayView<FVector2f> OutPoints, TConstArrayView<FVector2f> InPoints, bool bInParallel, const InTransformPointType& InTransformPoint)
{
	if (!ensure(OutPoints.Num() == InPoints.Num()))
	{
		return;
	}

	ForEachPointSlice(InPoints.Num(), bInParallel,
		[OutPoints, InPoints, &InTransformPoint](int32 InStart, int32 InCount)
		{
			// The written points can't overlap a local copy.
			const InTransformPointType TransformPoint = InTransformPoint;

			const FVector2f* const Source = InPoints.Slice(InStart, InCount).GetData();
			FVector2f* const Target = OutPoints.Slice(InStart, InCount).GetData();

			for (int32 Index = 0; Index < InCount; ++Index)
			{
				Target[Index] = TransformPoint(Source[Index]);
			}
		});
}

} // Anonymous namespace
} // Private

bool FViewport::Equals(const FViewport& InOther, float InTolerance) const
{
	return Position.Equals(InOther.Position, InTolerance)
		&& Size.Equals(InOther.Size, InTolerance);
}

FViewTransform::FViewTransform(FArguments InArgs)
	: ViewBox(MoveTemp(InArgs.ViewBox))
	, Viewport(MoveTemp(InArgs.Viewport))
{
	// Per-axis scale: maps a length in view box space to viewport space.
	VectorScale = Viewport.Size * Private::SafeInverse(ViewBox.Size);

	switch (InArgs.SizeMode)
	{
	case ESizeMode::Fit:
		VectorScale = FVector2f(VectorScale.GetMin());
		ScalarScale = VectorScale.X;
		break;

	case ESizeMode::FitWidth:
		VectorScale = FVector2f(VectorScale.X);
		ScalarScale = VectorScale.X;
		break;

	case ESizeMode::FitHeight:
		VectorScale = FVector2f(VectorScale.Y);
		ScalarScale = VectorScale.Y;
		break;

	case ESizeMode::Fill:
		VectorScale = FVector2f(VectorScale.GetMax());
		ScalarScale = VectorScale.X;
		break;

	case ESizeMode::Stretch:
	default:
		ScalarScale = FMath::Sqrt(VectorScale.X * VectorScale.Y);;
		break;
	}

	// Keep the point transform consistent with the chosen vector scale.
	UVScale = VectorScale * Private::SafeInverse(Viewport.Size);

	// Center the scaled content within the viewport (no-op for Stretch).
	Viewport.Position += (Viewport.Size - ViewBox.Size * VectorScale) * 0.5f;
}

FViewTransform::FViewTransform(FDirectArguments InArgs)
	: ViewBox(MoveTemp(InArgs.ViewBox))
	, VectorScale(InArgs.VectorScale)
	, ScalarScale(InArgs.ScalarScale)
{
	Viewport.Position = InArgs.ViewportPosition;
	Viewport.Size = FVector2f::UnitVector;
	UVScale = VectorScale;
}

bool FViewTransform::Equals(const FViewTransform& InOther, float InTolerance) const
{
	return VectorScale.Equals(InOther.VectorScale, InTolerance)
		&& FMath::IsNearlyEqual(ScalarScale, InOther.ScalarScale, InTolerance)
		&& Viewport.Equals(InOther.Viewport, InTolerance)
		&& ViewBox.Position.Equals(InOther.ViewBox.Position, InTolerance)
		&& ViewBox.Size.Equals(InOther.ViewBox.Size, InTolerance);
}

FVector2f FViewTransform::TransformPoint(FVector2f InPoint) const
{
	// Transform the view box space point into UV, then map into the target viewport
	const FVector2f UV = (InPoint - ViewBox.Position) * UVScale;
	return Viewport.Position + UV * Viewport.Size;
}

void FViewTransform::TransformPoints(TArrayView<FVector2f> OutPoints, TConstArrayView<FVector2f> InPoints, bool bInParallel) const
{
	Private::TransformEachPoint(OutPoints, InPoints, bInParallel,
		[Transform = *this](FVector2f InPoint)
		{
			return Transform.TransformPoint(InPoint);
		});
}

FVector2f FViewTransform::TransformVector(FVector2f InVector) const
{
	return InVector * VectorScale;
}

float FViewTransform::TransformScalar(float InScalar) const
{
	return InScalar * ScalarScale;
}

FVector2f FViewTransform::InverseTransformPoint(FVector2f InPoint) const
{
	// Map the viewport space point back into UV, then into the view box.
	const FVector2f UV = (InPoint - Viewport.Position) * Private::SafeInverse(Viewport.Size);
	return ViewBox.Position + UV * Private::SafeInverse(UVScale);
}

void FViewTransform::InverseTransformPoints(TArrayView<FVector2f> OutPoints, TConstArrayView<FVector2f> InPoints, bool bInParallel) const
{
	Private::TransformEachPoint(OutPoints, InPoints, bInParallel,
		[Transform = *this](FVector2f InPoint)
		{
			return Transform.InverseTransformPoint(InPoint);
		});
}

FVector2f FViewTransform::InverseTransformVector(FVector2f InVector) const
{
	return InVector * Private::SafeInverse(VectorScale);
}

float FViewTransform::InverseTransformScalar(float InScalar) const
{
	return FMath::IsNearlyZero(ScalarScale) ? 0.f : InScalar / ScalarScale;
}

} // UE::Doodle
