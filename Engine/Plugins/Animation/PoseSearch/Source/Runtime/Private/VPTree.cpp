// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearch/VPTree.h"

namespace UE::PoseSearch
{

void FVPTree::Reset()
{
	Nodes.Reset();
}

SIZE_T FVPTree::GetAllocatedSize() const
{
	return Nodes.GetAllocatedSize();
}

bool FVPTree::operator==(const FVPTree& Other) const
{
	return Nodes == Other.Nodes;
}

FArchive& operator<<(FArchive& Ar, FVPTree& VPTree)
{
	Ar << VPTree.Nodes;
	return Ar;
}

} // namespace UE::PoseSearch