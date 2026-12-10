// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSceneFunctions.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "DoodleScene.h"
#include "DoodleUtils.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Misc/EnumerateRange.h"
#include "Misc/Zip.h"
#include "Polyline.h"
#include "Primitives/DoodleEraser.h"
#include "Primitives/DoodlePrimitive.h"
#include "Primitives/DoodleSceneTransform.h"
#include "Templates/Function.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

template<typename InContainerType, typename InRangeType>
bool RemovePrimitives(TArray<int32>& OutIndices, InContainerType& InContainer, InRangeType&& InPrimitiveIds)
{
	OutIndices.Reset();

	for (TConstEnumerateRef<FGuid> PrimitiveId : EnumerateRange(InContainer.GetDescs().GetPrimitiveIds()))
	{
		if (InPrimitiveIds.Contains(*PrimitiveId))
		{
			OutIndices.Add(PrimitiveId.GetIndex());
		}
	}

	if (!OutIndices.IsEmpty())
	{
		InContainer.Remove(OutIndices);
		return true;
	}
	return false;
}

/** Offsets the scene transforms at the given indices. Returns true if any of them changed. */
bool OffsetSceneTransforms(FDoodleSceneTransforms& InOutSceneTransforms, TConstArrayView<int32> InIndices, FVector2f InOffset)
{
	const TArrayView<FVector2f> Offsets = InOutSceneTransforms.GetOffsetsMutable();

	bool bOffset = false;

	for (int32 Index : InIndices)
	{
		if (ensure(Offsets.IsValidIndex(Index)))
		{
			Offsets[Index] += InOffset;
			bOffset = true;
		}
	}

	return bOffset;
}

/** Adds the offsets of the primitives with the given descs and scene transforms that match the given ids */
void AddPrimitiveOffsets(TMap<FGuid, FVector2f>& OutOffsets, const FDoodlePrimitiveDescs& InDescs, const FDoodleSceneTransforms& InSceneTransforms, const TSet<FGuid>& InPrimitiveIds)
{
	const TConstArrayView<FVector2f> Offsets = InSceneTransforms.GetOffsets();
	const TConstArrayView<FGuid> PrimitiveIds = InDescs.GetPrimitiveIds();

	if (!ensure(Offsets.Num() == PrimitiveIds.Num()))
	{
		return;
	}

	for (const auto& [PrimitiveId, Offset] : UE::Zip(PrimitiveIds, Offsets))
	{
		if (InPrimitiveIds.Contains(PrimitiveId))
		{
			OutOffsets.Add(PrimitiveId, Offset);
		}
	}
}

} // Anonymous namespace
} // Private

int32 GetPrimitiveCount(const FDoodleScene& InScene)
{
	return InScene.Lines.Num()
		+ InScene.FreeLines.Num()
		+ InScene.Lassos.Num()
		+ InScene.Ellipses.Num()
		+ InScene.Rectangles.Num()
		+ InScene.Triangles.Num()
		+ InScene.Arrows.Num();
}

bool AppendPrimitives(FDoodleScene& InOutTargetScene, FDoodleScene&& InOtherScene)
{
	if (&InOutTargetScene == &InOtherScene || GetPrimitiveCount(InOtherScene) == 0)
	{
		return false;
	}

	InOutTargetScene.Lines.Append(MoveTemp(InOtherScene.Lines));
	InOutTargetScene.FreeLines.Append(MoveTemp(InOtherScene.FreeLines));
	InOutTargetScene.Lassos.Append(MoveTemp(InOtherScene.Lassos));
	InOutTargetScene.Ellipses.Append(MoveTemp(InOtherScene.Ellipses));
	InOutTargetScene.Rectangles.Append(MoveTemp(InOtherScene.Rectangles));
	InOutTargetScene.Triangles.Append(MoveTemp(InOtherScene.Triangles));
	InOutTargetScene.Arrows.Append(MoveTemp(InOtherScene.Arrows));
	InOutTargetScene.Erasers.Append(MoveTemp(InOtherScene.Erasers));

	ResetPrimitives(InOtherScene);
	InOtherScene.MarkDirty();

	InOutTargetScene.MarkDirty();
	return true;
}

bool RemovePrimitives(FDoodleScene& InOutTargetScene, const TSet<FGuid>& InPrimitiveIds)
{
	if (InPrimitiveIds.IsEmpty())
	{
		return false;
	}

	TArray<int32> Indices;
	Indices.Reserve(InPrimitiveIds.Num());

	bool bRemoved = false;

	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Lines     , InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.FreeLines , InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Lassos    , InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Ellipses  , InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Rectangles, InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Triangles , InPrimitiveIds);
	bRemoved |= Private::RemovePrimitives(Indices, InOutTargetScene.Arrows    , InPrimitiveIds);

	if (bRemoved)
	{
		InOutTargetScene.Erasers.RemoveErasers(InPrimitiveIds);
		InOutTargetScene.MarkDirty();
	}
	return bRemoved;
}

FScenePrimitiveIndices FScenePrimitiveIndices::Find(const FDoodleScene& InScene, const TSet<FGuid>& InPrimitiveIds)
{
	FScenePrimitiveIndices PrimitiveIndices;
	PrimitiveIndices.GeometryChangeId = InScene.GetGeometryChangeId();
	if (InPrimitiveIds.IsEmpty())
	{
		return PrimitiveIndices;
	}

	PrimitiveIndices.Indices.Reserve(FMath::Min(InPrimitiveIds.Num(), GetPrimitiveCount(InScene)));

	ForEachPrimitiveDescs(InScene,
		[&PrimitiveIndices, &InPrimitiveIds](const FDoodlePrimitiveDescs& InDescs)
		{
			PrimitiveIndices.Ranges.Add(PrimitiveIndices.Indices.Num());

			for (TConstEnumerateRef<FGuid> PrimitiveId : EnumerateRange(InDescs.GetPrimitiveIds()))
			{
				if (InPrimitiveIds.Contains(*PrimitiveId))
				{
					PrimitiveIndices.Indices.Add(PrimitiveId.GetIndex());
				}
			}
		});

	return PrimitiveIndices;
}

bool OffsetPrimitives(FDoodleScene& InOutTargetScene, const FScenePrimitiveIndices& InIndices, FVector2f InOffset)
{
	if (InOffset.IsZero())
	{
		return false;
	}

	if (InIndices.GetGeometryChangeId() != InOutTargetScene.GetGeometryChangeId())
	{
		return false;
	}

	bool bOffset = false;
	int32 ContainerIndex = 0;

	ForEachSceneTransforms(InOutTargetScene,
		[&InIndices, &bOffset, &ContainerIndex, InOffset](FDoodleSceneTransforms& InOutSceneTransforms)
		{
			const TConstArrayView<int32> Indices = GetSlicedViewSafe(InIndices.GetIndices(), InIndices.GetRanges(), ContainerIndex);
			bOffset |= Private::OffsetSceneTransforms(InOutSceneTransforms, Indices, InOffset);
			++ContainerIndex;
		});

	if (bOffset)
	{
		InOutTargetScene.MarkDirty(ESceneChangeType::Transform);
	}
	return bOffset;
}

bool ErasePrimitives(FDoodleScene& InOutTargetScene, const FGuid& InEraserId, TConstArrayView<FErasePath> InPaths, const FEraserStyle& InStyle)
{
	if (!InEraserId.IsValid() || InStyle.Size <= 0.f || InStyle.Tip.Opacity <= 0.f || InPaths.IsEmpty())
	{
		return false;
	}

	TSet<FGuid> PrimitiveIds;
	PrimitiveIds.Reserve(InPaths.Num());
	for (const FErasePath& Path : InPaths)
	{
		PrimitiveIds.Add(Path.PrimitiveId);
	}

	// The erasers keep their paths relative to their primitive's offset
	TMap<FGuid, FVector2f> Offsets;
	Offsets.Reserve(PrimitiveIds.Num());
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Lines.GetDescs()     , InOutTargetScene.Lines.GetSceneTransforms()     , PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.FreeLines.GetDescs() , InOutTargetScene.FreeLines.GetSceneTransforms() , PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Lassos.GetDescs()    , InOutTargetScene.Lassos.GetSceneTransforms()    , PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Ellipses.GetDescs()  , InOutTargetScene.Ellipses.GetSceneTransforms()  , PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Rectangles.GetDescs(), InOutTargetScene.Rectangles.GetSceneTransforms(), PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Triangles.GetDescs() , InOutTargetScene.Triangles.GetSceneTransforms() , PrimitiveIds);
	Private::AddPrimitiveOffsets(Offsets, InOutTargetScene.Arrows.GetDescs()    , InOutTargetScene.Arrows.GetSceneTransforms()    , PrimitiveIds);

	bool bChanged = false;

	for (const FErasePath& Path : InPaths)
	{
		const FVector2f* const Offset = Offsets.Find(Path.PrimitiveId);
		if (!Offset || Path.Points.IsEmpty())
		{
			continue;
		}

		// The radius is a third axis, so that simplifying keeps the points where only the width changes
		TArray<FVector3f> LocalPoints;
		LocalPoints.Reserve(Path.Points.Num());
		for (int32 PointIndex = 0; PointIndex < Path.Points.Num(); ++PointIndex)
		{
			const FVector2f LocalPoint = Path.Points[PointIndex] - *Offset;
			const float Scale = Path.Scales.IsValidIndex(PointIndex) ? Path.Scales[PointIndex] : 1.f;
			LocalPoints.Emplace(LocalPoint.X, LocalPoint.Y, InStyle.Size * Scale * 0.5f);
		}

		constexpr float ClusterTolerance = 0.f;
		constexpr float SimplifyToleranceWidthFraction = 0.015625f;

		UE::Geometry::TPolyline<float, 3> Polyline(LocalPoints);
		Polyline.Simplify(ClusterTolerance, InStyle.Size * SimplifyToleranceWidthFraction);

		TArray<FVector2f> Points;
		Points.Reserve(Polyline.VertexCount());

		TArray<float> Scales;
		Scales.Reserve(Polyline.VertexCount());

		for (const FVector3f& Vertex : Polyline.GetVertices())
		{
			Points.Emplace(Vertex.X, Vertex.Y);
			Scales.Add(Vertex.Z * 2.f / InStyle.Size);
		}

		InOutTargetScene.Erasers.AddEraser(InEraserId, Path.PrimitiveId, Points, Scales, InStyle);
		bChanged = true;
	}

	if (bChanged)
	{
		InOutTargetScene.MarkDirty(ESceneChangeType::Erase);
	}
	return bChanged;
}

void ResetPrimitives(FDoodleScene& InOutScene)
{
	// Nothing to reset
	if (GetPrimitiveCount(InOutScene) == 0)
	{
		return;
	}

	InOutScene = FDoodleScene();
	InOutScene.MarkDirty();
}

void ForEachPrimitiveDescs(const FDoodleScene& InScene, TFunctionRef<void(const FDoodlePrimitiveDescs&)> InFunc)
{
	InFunc(InScene.Lines.GetDescs());
	InFunc(InScene.FreeLines.GetDescs());
	InFunc(InScene.Lassos.GetDescs());
	InFunc(InScene.Ellipses.GetDescs());
	InFunc(InScene.Rectangles.GetDescs());
	InFunc(InScene.Triangles.GetDescs());
	InFunc(InScene.Arrows.GetDescs());
}

void ForEachBrushStyles(const FDoodleScene& InScene, TFunctionRef<void(const FDoodleBrushStyles&)> InFunc)
{
	InFunc(InScene.Lines.GetBrushStyles());
	InFunc(InScene.FreeLines.GetBrushStyles());
	InFunc(InScene.Lassos.GetBrushStyles());
	InFunc(InScene.Ellipses.GetBrushStyles());
	InFunc(InScene.Rectangles.GetBrushStyles());
	InFunc(InScene.Triangles.GetBrushStyles());
	InFunc(InScene.Arrows.GetBrushStyles());
}

void ForEachBrushStyles(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FDoodleBrushStyles&, const FDoodleBrushStyles&)> InFunc)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	InFunc(OutTarget.Lines.GetBrushStylesMutable(), InSource.Lines.GetBrushStyles());
	InFunc(OutTarget.FreeLines.GetBrushStylesMutable(), InSource.FreeLines.GetBrushStyles());
	InFunc(OutTarget.Lassos.GetBrushStylesMutable(), InSource.Lassos.GetBrushStyles());
	InFunc(OutTarget.Ellipses.GetBrushStylesMutable(), InSource.Ellipses.GetBrushStyles());
	InFunc(OutTarget.Rectangles.GetBrushStylesMutable(), InSource.Rectangles.GetBrushStyles());
	InFunc(OutTarget.Triangles.GetBrushStylesMutable(), InSource.Triangles.GetBrushStyles());
	InFunc(OutTarget.Arrows.GetBrushStylesMutable(), InSource.Arrows.GetBrushStyles());
}

void ForEachSceneTransforms(const FDoodleScene& InScene, TFunctionRef<void(const FDoodleSceneTransforms&)> InFunc)
{
	InFunc(InScene.Lines.GetSceneTransforms());
	InFunc(InScene.FreeLines.GetSceneTransforms());
	InFunc(InScene.Lassos.GetSceneTransforms());
	InFunc(InScene.Ellipses.GetSceneTransforms());
	InFunc(InScene.Rectangles.GetSceneTransforms());
	InFunc(InScene.Triangles.GetSceneTransforms());
	InFunc(InScene.Arrows.GetSceneTransforms());
}

void ForEachSceneTransforms(FDoodleScene& InOutScene, TFunctionRef<void(FDoodleSceneTransforms&)> InFunc)
{
	InFunc(InOutScene.Lines.GetSceneTransformsMutable());
	InFunc(InOutScene.FreeLines.GetSceneTransformsMutable());
	InFunc(InOutScene.Lassos.GetSceneTransformsMutable());
	InFunc(InOutScene.Ellipses.GetSceneTransformsMutable());
	InFunc(InOutScene.Rectangles.GetSceneTransformsMutable());
	InFunc(InOutScene.Triangles.GetSceneTransformsMutable());
	InFunc(InOutScene.Arrows.GetSceneTransformsMutable());
}

void ForEachSceneTransforms(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FDoodleSceneTransforms&, const FDoodleSceneTransforms&)> InFunc)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	InFunc(OutTarget.Lines.GetSceneTransformsMutable(), InSource.Lines.GetSceneTransforms());
	InFunc(OutTarget.FreeLines.GetSceneTransformsMutable(), InSource.FreeLines.GetSceneTransforms());
	InFunc(OutTarget.Lassos.GetSceneTransformsMutable(), InSource.Lassos.GetSceneTransforms());
	InFunc(OutTarget.Ellipses.GetSceneTransformsMutable(), InSource.Ellipses.GetSceneTransforms());
	InFunc(OutTarget.Rectangles.GetSceneTransformsMutable(), InSource.Rectangles.GetSceneTransforms());
	InFunc(OutTarget.Triangles.GetSceneTransformsMutable(), InSource.Triangles.GetSceneTransforms());
	InFunc(OutTarget.Arrows.GetSceneTransformsMutable(), InSource.Arrows.GetSceneTransforms());
}

void TransformScenePoints(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(TArrayView<FVector2f>, TConstArrayView<FVector2f>)> InTransform)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	auto TransformPoints = [&InTransform](TArrayView<FVector2f> OutTargetPoints, TConstArrayView<FVector2f> InSourcePoints)
		{
			if (ensure(OutTargetPoints.Num() == InSourcePoints.Num()))
			{
				InTransform(OutTargetPoints, InSourcePoints);
			}
		};

	TransformPoints(OutTarget.Lines.GetAllPointsMutable(), InSource.Lines.GetAllPoints());
	TransformPoints(OutTarget.FreeLines.GetAllPointsMutable(), InSource.FreeLines.GetAllPoints());
	TransformPoints(OutTarget.Lassos.GetAllPointsMutable(), InSource.Lassos.GetAllPoints());
	TransformPoints(OutTarget.Ellipses.GetCentersMutable(), InSource.Ellipses.GetCenters());
	TransformPoints(OutTarget.Rectangles.GetPointsMutable(), InSource.Rectangles.GetPoints());
	TransformPoints(OutTarget.Triangles.GetAllPointsMutable(), InSource.Triangles.GetAllPoints());
	TransformPoints(OutTarget.Arrows.GetAllPointsMutable(), InSource.Arrows.GetAllPoints());
}

void TransformSceneVectors(FDoodleScene& OutTarget, const FDoodleScene& InSource, TFunctionRef<void(FVector2f&, FVector2f)> InTransform)
{
	if (OutTarget.GetGeometryChangeId() != InSource.GetGeometryChangeId() || !ensure(GetPrimitiveCount(OutTarget) == GetPrimitiveCount(InSource)))
	{
		return;
	}

	auto TransformVectors = [&InTransform](TArrayView<FVector2f> OutTargetVectors, TConstArrayView<FVector2f> InSourceVectors)
		{
			if (ensure(OutTargetVectors.Num() == InSourceVectors.Num()))
			{
				for (const auto& [TargetVector, SourceVector] : UE::Zip(OutTargetVectors, InSourceVectors))
				{
					InTransform(TargetVector, SourceVector);
				}
			}
		};

	// Only Ellipses and Rectangles have vector properties
	TransformVectors(OutTarget.Ellipses.GetRadiiMutable(), InSource.Ellipses.GetRadii());
	TransformVectors(OutTarget.Rectangles.GetSizesMutable(), InSource.Rectangles.GetSizes());
}

} // UE::Doodle
