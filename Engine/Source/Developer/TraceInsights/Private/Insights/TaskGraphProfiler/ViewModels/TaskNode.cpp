// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TaskNode.h"

#define LOCTEXT_NAMESPACE "UE::Insights::TaskGraphProfiler::FTaskNode"

namespace UE::Insights::TaskGraphProfiler
{

INSIGHTS_IMPLEMENT_RTTI(FTaskNode)

const FText FTaskNode::GetDisplayName() const
{
	return FText::FromString(FString::Printf(TEXT("task_%d"), GetRowIndex()));
}

} // namespace UE::Insights::TaskGraphProfiler

#undef LOCTEXT_NAMESPACE
