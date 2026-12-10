// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyPoseAdapter.h"
#include "Rigs/RigHierarchy.h"

URigHierarchy* FRigHierarchyPoseAdapter::GetHierarchy() const
{
	if(WeakHierarchy.IsValid())
	{
		return WeakHierarchy.Get();
	}
	return nullptr;
}

void FRigHierarchyPoseAdapter::PostLinked(URigHierarchy* InHierarchy)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FRigHierarchyPoseAdapter::PostLinked);
	LLM_SCOPE_BYTAG(ControlRig_PoseAdapter);
	WeakHierarchy = InHierarchy;
	LastStorageLayoutVersion = InHierarchy->GetStorageLayoutVersion();
}

void FRigHierarchyPoseAdapter::PreUnlinked(URigHierarchy* InHierarchy)
{
	LastStorageLayoutVersion = TNumericLimits<uint32>::Max();
}

void FRigHierarchyPoseAdapter::PostUnlinked(URigHierarchy* InHierarchy)
{
	WeakHierarchy.Reset();
}

bool FRigHierarchyPoseAdapter::IsLinkedTo(const URigHierarchy* InHierarchy) const
{
	check(InHierarchy);
	return IsLinked() && (GetHierarchy() == InHierarchy);
}

bool FRigHierarchyPoseAdapter::IsUpdateToDate(const URigHierarchy* InHierarchy) const
{
	check(InHierarchy);
	if(!IsLinkedTo(InHierarchy))
	{
		return false;
	}
	return LastStorageLayoutVersion == InHierarchy->GetStorageLayoutVersion();
}

TTuple<FRigComputedTransform*, FRigTransformDirtyState*> FRigHierarchyPoseAdapter::GetElementTransformStorage(
	const FRigElementKeyAndIndex& InKeyAndIndex, ERigTransformType::Type InTransformType, ERigTransformStorageType::Type InStorageType) const
{
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		return Hierarchy->GetElementTransformStorage(InKeyAndIndex, InTransformType, InStorageType);
	}
	return {nullptr, nullptr};
}

