// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodleSceneTransform.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

FVector2f FPrimitiveSceneTransform::TransformPoint(FVector2f InPoint) const
{
	return InPoint + Offset;
}

FBox2f FPrimitiveSceneTransform::TransformBox(const FBox2f& InBox) const
{
	if (!InBox.bIsValid)
	{
		return InBox;
	}
	return InBox.ShiftBy(Offset);
}

FTransform2f FPrimitiveSceneTransform::ToTransform2f() const
{
	return FTransform2f(Offset);
}

FPrimitiveSceneTransform FDoodleSceneTransforms::GetSceneTransform(int32 InIndex) const
{
	if (!ensure(Offsets.IsValidIndex(InIndex)))
	{
		return FPrimitiveSceneTransform();
	}

	return FPrimitiveSceneTransform
		{
			.Offset = Offsets[InIndex],
		};
}

void FDoodleSceneTransforms::AddSceneTransform(const FPrimitiveSceneTransform& InTransform)
{
	Offsets.Add(InTransform.Offset);
}

void FDoodleSceneTransforms::ReserveSceneTransforms(int32 InNum)
{
	Offsets.Reserve(InNum);
}

void FDoodleSceneTransforms::AppendSceneTransforms(FDoodleSceneTransforms&& InOther)
{
	Offsets.Append(MoveTemp(InOther.Offsets));
}

void FDoodleSceneTransforms::RemoveSceneTransforms(TConstArrayView<int32> InSortedIndices)
{
	RemoveGroupsSafe(Offsets, 1, InSortedIndices);
}

void FDoodleSceneTransforms::ShrinkSceneTransforms()
{
	Offsets.Shrink();
}

void FDoodleSceneTransforms::EmptySceneTransforms()
{
	Offsets.Empty();
}

SIZE_T FDoodleSceneTransforms::GetSceneTransformsAllocatedSize() const
{
	return Offsets.GetAllocatedSize();
}

} // UE::Doodle
