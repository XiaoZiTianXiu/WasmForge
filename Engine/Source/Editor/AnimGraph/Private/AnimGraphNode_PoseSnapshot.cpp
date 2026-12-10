// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_PoseSnapshot.h"

/////////////////////////////////////////////////////
// UAnimGraphNode_LocalCachePose

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGraphNode_PoseSnapshot)

#define LOCTEXT_NAMESPACE "A3Nodes"

UAnimGraphNode_PoseSnapshot::UAnimGraphNode_PoseSnapshot(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FText UAnimGraphNode_PoseSnapshot::GetTooltipText() const
{
	return LOCTEXT("UAnimGraphNode_PoseSnapshot_Tooltip", "Returns local space pose snapshot.");
}

FText UAnimGraphNode_PoseSnapshot::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("UAnimGraphNode_PoseSnapshot_Title", "Pose Snapshot");
}

FText UAnimGraphNode_PoseSnapshot::GetMenuCategory() const
{
	return LOCTEXT("UAnimGraphNode_PoseSnapshot_Category", "Animation|Poses");
}

#undef LOCTEXT_NAMESPACE
