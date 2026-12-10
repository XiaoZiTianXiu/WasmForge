// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_LocalRefPose.h"

/////////////////////////////////////////////////////
// UAnimGraphNode_LocalRefPose

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGraphNode_LocalRefPose)

#define LOCTEXT_NAMESPACE "A3Nodes"

UAnimGraphNode_LocalRefPose::UAnimGraphNode_LocalRefPose(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Node.SetRefPoseType(EIT_LocalSpace);
}

FText UAnimGraphNode_LocalRefPose::GetTooltipText() const
{
	return LOCTEXT("UAnimGraphNode_LocalRefPose_Tooltip", "Returns local space reference pose.");
}

FText UAnimGraphNode_LocalRefPose::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("UAnimGraphNode_LocalRefPose_Title", "Local Space Ref Pose");
}

#undef LOCTEXT_NAMESPACE
