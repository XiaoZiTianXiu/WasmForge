// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraphNode_AnimGenController.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimRootMotionProvider.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGraphNode_AnimGenController)

#define LOCTEXT_NAMESPACE "AnimGraphNode_AnimGenController"


FLinearColor UAnimGraphNode_AnimGenController::GetNodeTitleColor() const
{
	return FLinearColor(0.92f, 0.67f, 0.20f);
}

FText UAnimGraphNode_AnimGenController::GetTooltipText() const
{
	return LOCTEXT("NodeToolTip", "AnimGen Machine Learning based Controller");
}

FText UAnimGraphNode_AnimGenController::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("NodeTitle", "AnimGenController");
}

FText UAnimGraphNode_AnimGenController::GetMenuCategory() const
{
	return LOCTEXT("NodeCategory", "Animation|AnimGen");
}

void UAnimGraphNode_AnimGenController::GetOutputLinkAttributes(FNodeAttributeArray& OutAttributes) const
{
	if (UE::Anim::IAnimRootMotionProvider::Get())
	{
		OutAttributes.Add(UE::Anim::IAnimRootMotionProvider::AttributeName);
	}
}

#undef LOCTEXT_NAMESPACE
