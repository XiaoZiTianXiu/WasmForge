// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionConditionViewModel.h"
#include "StateTreeState.h"

FAvaTransitionConditionViewModel::FAvaTransitionConditionViewModel(const FStateTreeEditorNode& InEditorNode)
	: FAvaTransitionNodeViewModel(InEditorNode)
{
}

TArrayView<FStateTreeEditorNode> FAvaTransitionConditionViewModel::GetNodes(UStateTreeState& InState) const
{
	return InState.EnterConditions;
}
