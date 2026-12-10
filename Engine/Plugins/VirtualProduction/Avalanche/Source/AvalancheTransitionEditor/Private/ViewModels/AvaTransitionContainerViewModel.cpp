// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionContainerViewModel.h"
#include "AvaTransitionEditorViewModel.h"
#include "AvaTransitionTreeEditorData.h"
#include "AvaTransitionViewModelSharedData.h"
#include "StateTreeState.h"

FAvaTransitionContainerViewModel::FAvaTransitionContainerViewModel(UStateTreeState* InState)
	: StateWeak(InState)
{
}

UStateTreeState* FAvaTransitionContainerViewModel::GetState() const
{
	return StateWeak.Get();
}

UAvaTransitionTreeEditorData* FAvaTransitionContainerViewModel::GetEditorData() const
{
	if (TSharedPtr<FAvaTransitionEditorViewModel> EditorViewModel = GetSharedData()->GetEditorViewModel())
	{
		return EditorViewModel->GetEditorData();
	}
	return nullptr;
}

bool FAvaTransitionContainerViewModel::IsValid() const
{
	return StateWeak.IsValid();
}
