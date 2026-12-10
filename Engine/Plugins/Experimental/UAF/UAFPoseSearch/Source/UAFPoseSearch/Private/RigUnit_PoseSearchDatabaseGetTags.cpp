// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_PoseSearchDatabaseGetTags.h"
#include "PoseSearch/PoseSearchLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_PoseSearchDatabaseGetTags)

FRigUnit_PoseSearchDatabaseGetTags_Execute()
{
	if (Database)
	{
		UPoseSearchLibrary::GetDatabaseTags(Database, OutTags);
	}
}