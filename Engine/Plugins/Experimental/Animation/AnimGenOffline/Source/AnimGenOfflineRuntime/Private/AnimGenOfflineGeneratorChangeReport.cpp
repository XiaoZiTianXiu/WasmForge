// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorChangeReport.h"

#include "HAL/Platform.h"
#include "UObject/Class.h"

const TCHAR* LexToString(EAnimGenOfflineGeneratorChangeItem Item)
{
	switch (Item)
	{
	case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText:
		return TEXT("anim_description_text");
	case EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys:
		return TEXT("anim_description_keys");
	case EAnimGenOfflineGeneratorChangeItem::MovementSource:
		return TEXT("movement_source");
	case EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys:
		return TEXT("pose_target_keys");
	case EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys:
		return TEXT("target_transform_keys");
	case EAnimGenOfflineGeneratorChangeItem::TargetPoses:
		return TEXT("target_poses");
	case EAnimGenOfflineGeneratorChangeItem::TargetTransforms:
		return TEXT("target_transforms");
	default:
		return TEXT("unknown");
	}
}

const TCHAR* LexToString(EAnimGenOfflineGeneratorChangeDropReason DropReason)
{
	switch (DropReason)
	{
	case EAnimGenOfflineGeneratorChangeDropReason::None:
		return TEXT("none");
	case EAnimGenOfflineGeneratorChangeDropReason::NotSupported:
		return TEXT("not_supported");
	case EAnimGenOfflineGeneratorChangeDropReason::NoGenerator:
		return TEXT("no_generator");
	case EAnimGenOfflineGeneratorChangeDropReason::AdoptedAsText:
		return TEXT("adopted_as_text");
	case EAnimGenOfflineGeneratorChangeDropReason::OutsideGrid:
		return TEXT("outside_grid");
	case EAnimGenOfflineGeneratorChangeDropReason::SameFrame:
		return TEXT("same_frame");
	case EAnimGenOfflineGeneratorChangeDropReason::CharacterMeshChanged:
		return TEXT("character_mesh_changed");
	default:
		return TEXT("unknown");
	}
}

int32 FAnimGenOfflineGeneratorChangeReport::GetNumDropped() const
{
	int32 NumDropped = 0;
	for (const FAnimGenOfflineGeneratorChangeEntry& Entry : Entries)
	{
		if (Entry.DropReason != EAnimGenOfflineGeneratorChangeDropReason::None)
		{
			++NumDropped;
		}
	}
	return NumDropped;
}

void FAnimGenOfflineGeneratorChangeReport::Reset()
{
	PreviousClass.Reset();
	NewClass.Reset();
	Entries.Reset();
}
