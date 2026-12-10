// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_IsRecentlyRendered.h"
#include "SkeletalRenderPublic.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_IsRecentlyRendered)

FRigUnit_IsRecentlyRendered_Execute()
{
	if (const USkinnedMeshComponent* Component = MeshComponent)
	{
		if (const FSkeletalMeshObject* MeshObject = Component->GetMeshObject())
		{
			// We are considered recently rendered if we are, or we are set to always tick & refresh, or we haven't been updated yet
			Result =
				Component->bRecentlyRendered ||
				// TODO: Enable this once the content is ready
				//Component->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones ||
				!MeshObject->bHasBeenUpdatedAtLeastOnce;
		}
		else
		{
			Result = false;
		}
	}
	else
	{
		Result = false;
	}
}
