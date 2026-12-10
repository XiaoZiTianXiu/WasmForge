// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Primitives/DoodlePrimitive.h"
#include "DoodleUtils.h"

namespace UE::Doodle
{

void FDoodlePrimitiveDescs::AddDesc(const FPrimitiveDesc& InDesc)
{
	PrimitiveIds.Add(FGuid::NewGuid());
	DrawOrders.Add(InDesc.DrawOrder);
}

void FDoodlePrimitiveDescs::ReserveDescs(int32 InNum)
{
	PrimitiveIds.Reserve(InNum);
	DrawOrders.Reserve(InNum);
}

void FDoodlePrimitiveDescs::AppendDescs(FDoodlePrimitiveDescs&& InOther)
{
	PrimitiveIds.Append(MoveTemp(InOther.PrimitiveIds));
	DrawOrders.Append(MoveTemp(InOther.DrawOrders));
}

void FDoodlePrimitiveDescs::RemoveDescs(TConstArrayView<int32> InSortedIndices)
{
	RemoveGroupsSafe(PrimitiveIds, 1, InSortedIndices);
	RemoveGroupsSafe(DrawOrders, 1, InSortedIndices);
}

void FDoodlePrimitiveDescs::ShrinkDescs()
{
	PrimitiveIds.Shrink();
	DrawOrders.Shrink();
}

void FDoodlePrimitiveDescs::EmptyDescs()
{
	PrimitiveIds.Empty();
	DrawOrders.Empty();
}

SIZE_T FDoodlePrimitiveDescs::GetDescsAllocatedSize() const
{
	return PrimitiveIds.GetAllocatedSize()
		+ DrawOrders.GetAllocatedSize();
}

} // UE::Doodle
