// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_PoseSearchResultGetSelectedDatabase.h"
#include "PoseSearch/PoseSearchDatabase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_PoseSearchResultGetSelectedDatabase)

FRigUnit_PoseSearchResultGetSelectedDatabase_Execute()
{
	if (PoseSearchResult.SelectedDatabase)
	{
		OutDatabase = const_cast<UPoseSearchDatabase*>(PoseSearchResult.SelectedDatabase.Get());
	}
}