// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGraph/AnimGraphNode_WarpTest.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGraphNode_WarpTest)

#define LOCTEXT_NAMESPACE "AnimationWarping"

UAnimGraphNode_WarpTest::UAnimGraphNode_WarpTest(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

FText UAnimGraphNode_WarpTest::GetTooltipText() const
{
	return LOCTEXT("WarpTestTooltip", "Warp Test Node");
}

FText UAnimGraphNode_WarpTest::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("WarpTest", "Warp Test Node");
}

FLinearColor UAnimGraphNode_WarpTest::GetNodeTitleColor() const
{
	return FLinearColor(FColor(153.f, 0.f, 0.f));
}

#undef LOCTEXT_NAMESPACE
