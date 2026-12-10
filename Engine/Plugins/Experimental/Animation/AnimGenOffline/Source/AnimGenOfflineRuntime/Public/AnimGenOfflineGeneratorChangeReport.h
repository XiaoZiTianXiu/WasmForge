// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Misc/FrameNumber.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UClass;

// The kinds of input a pose generator switch carries over or drops.
enum class EAnimGenOfflineGeneratorChangeItem : uint8
{
	AnimDescriptionText,
	AnimDescriptionKeys,
	MovementSource,
	PoseTargetKeys,
	TargetTransformKeys,
	TargetPoses,
	TargetTransforms
};

// Why a pose generator switch dropped an input.
enum class EAnimGenOfflineGeneratorChangeDropReason : uint8
{
	None,
	NotSupported,
	NoGenerator,
	AdoptedAsText,
	OutsideGrid,
	SameFrame,
	CharacterMeshChanged
};

// The name a switch report uses for an item, such as pose_target_keys, and for a drop reason, such as not_supported.
ANIMGENOFFLINERUNTIME_API const TCHAR* LexToString(EAnimGenOfflineGeneratorChangeItem Item);
ANIMGENOFFLINERUNTIME_API const TCHAR* LexToString(EAnimGenOfflineGeneratorChangeDropReason DropReason);

// One entry of a switch report. A reason other than None marks a drop. Ticks are the key ticks it covers.
struct FAnimGenOfflineGeneratorChangeEntry
{
	EAnimGenOfflineGeneratorChangeItem Item = EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText;
	EAnimGenOfflineGeneratorChangeDropReason DropReason = EAnimGenOfflineGeneratorChangeDropReason::None;

	// The id of the pose target channel for pose target keys, None for every other item.
	FName ChannelId;

	// How many keys or stored targets the entry covers. One for the description text and the movement source.
	int32 NumItems = 0;
	TArray<FFrameNumber> Ticks;
};

// What the last pose generator switch of a section carried over and dropped.
struct FAnimGenOfflineGeneratorChangeReport
{
	TWeakObjectPtr<UClass> PreviousClass;
	TWeakObjectPtr<UClass> NewClass;
	TArray<FAnimGenOfflineGeneratorChangeEntry> Entries;

	// The number of entries that are drops.
	ANIMGENOFFLINERUNTIME_API int32 GetNumDropped() const;
	ANIMGENOFFLINERUNTIME_API void Reset();
};
