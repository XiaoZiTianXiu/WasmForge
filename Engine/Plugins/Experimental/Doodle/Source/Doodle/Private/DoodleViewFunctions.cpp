// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleViewFunctions.h"
#include "DoodleScene.h"
#include "DoodleSceneFunctions.h"
#include "DoodleView.h"
#include "Misc/Zip.h"
#include "Primitives/DoodleEraser.h"
#include "Primitives/DoodleSceneTransform.h"
#include "Templates/Function.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Copies the source erasers into the target, passing their points and brush sizes through the given functions */
void TransformErasers(FDoodleErasers& OutTarget, const FDoodleErasers& InSource, TFunctionRef<FVector2f(FVector2f)> InTransformPoint, TFunctionRef<float(float)> InTransformScalar)
{
	OutTarget = InSource;

	// Relative to their primitive's offset, which is added after the transform, so they still transform as points
	for (FVector2f& Point : OutTarget.GetAllPointsMutable())
	{
		Point = InTransformPoint(Point);
	}

	for (float& BrushSize : OutTarget.GetBrushSizesMutable())
	{
		BrushSize = InTransformScalar(BrushSize);
	}
}

} // Anonymous namespace
} // Private

void ViewTransformScene(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform, bool bInParallel)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	TransformScenePoints(OutTarget, InSource,
		[&InViewTransform, bInParallel](TArrayView<FVector2f> OutTargetPoints, TConstArrayView<FVector2f> InSourcePoints)
		{
			InViewTransform.TransformPoints(OutTargetPoints, InSourcePoints, bInParallel);
		});

	TransformSceneVectors(OutTarget, InSource,
		[&InViewTransform](FVector2f& OutVector, FVector2f InVector)
		{
			OutVector = InViewTransform.TransformVector(InVector);
		});

	ForEachBrushStyles(OutTarget, InSource,
		[&InViewTransform](FDoodleBrushStyles& OutStyles, const FDoodleBrushStyles& InStyles)
		{
			for (const auto& [TargetBrushSize, SourceBrushSize] : UE::Zip(OutStyles.GetBrushSizesMutable(), InStyles.GetBrushSizes()))
			{
				TargetBrushSize = InViewTransform.TransformScalar(SourceBrushSize);
			}
		});

	ViewTransformErasers(OutTarget.Erasers, InSource.Erasers, InViewTransform);
	ViewTransformSceneTransforms(OutTarget, InSource, InViewTransform);
}

void ViewTransformErasers(FDoodleErasers& OutTarget, const FDoodleErasers& InSource, const FViewTransform& InViewTransform)
{
	Private::TransformErasers(OutTarget, InSource,
		[&InViewTransform](FVector2f InPoint)
		{
			return InViewTransform.TransformPoint(InPoint);
		},
		[&InViewTransform](float InScalar)
		{
			return InViewTransform.TransformScalar(InScalar);
		});
}

void ViewTransformSceneTransforms(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform)
{
	// A scene transform's offset is a displacement vector of the built geometry
	ForEachSceneTransforms(OutTarget, InSource,
		[&InViewTransform](FDoodleSceneTransforms& OutTransforms, const FDoodleSceneTransforms& InTransforms)
		{
			for (const auto& [TargetOffset, SourceOffset] : UE::Zip(OutTransforms.GetOffsetsMutable(), InTransforms.GetOffsets()))
			{
				TargetOffset = InViewTransform.TransformVector(SourceOffset);
			}
		});
}

void ViewInverseTransformScene(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform, bool bInParallel)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	TransformScenePoints(OutTarget, InSource,
		[&InViewTransform, bInParallel](TArrayView<FVector2f> OutTargetPoints, TConstArrayView<FVector2f> InSourcePoints)
		{
			InViewTransform.InverseTransformPoints(OutTargetPoints, InSourcePoints, bInParallel);
		});

	TransformSceneVectors(OutTarget, InSource, 
		[&InViewTransform](FVector2f& OutVector, FVector2f InVector)
		{
			OutVector = InViewTransform.InverseTransformVector(InVector);
		});

	ForEachBrushStyles(OutTarget, InSource,
		[&InViewTransform](FDoodleBrushStyles& OutStyles, const FDoodleBrushStyles& InStyles)
		{
			for (const auto& [TargetBrushSize, SourceBrushSize] : UE::Zip(OutStyles.GetBrushSizesMutable(), InStyles.GetBrushSizes()))
			{
				TargetBrushSize = InViewTransform.InverseTransformScalar(SourceBrushSize);
			}
		});

	Private::TransformErasers(OutTarget.Erasers, InSource.Erasers,
		[&InViewTransform](FVector2f InPoint)
		{
			return InViewTransform.InverseTransformPoint(InPoint);
		},
		[&InViewTransform](float InScalar)
		{
			return InViewTransform.InverseTransformScalar(InScalar);
		});

	// A scene transform's offset is a displacement vector of the built geometry
	ForEachSceneTransforms(OutTarget, InSource,
		[&InViewTransform](FDoodleSceneTransforms& OutTransforms, const FDoodleSceneTransforms& InTransforms)
		{
			for (const auto& [TargetOffset, SourceOffset] : UE::Zip(OutTransforms.GetOffsetsMutable(), InTransforms.GetOffsets()))
			{
				TargetOffset = InViewTransform.InverseTransformVector(SourceOffset);
			}
		});
}

} // UE::Doodle
