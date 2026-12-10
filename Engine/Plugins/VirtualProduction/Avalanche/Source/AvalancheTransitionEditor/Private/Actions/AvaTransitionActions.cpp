// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionActions.h"
#include "ViewModels/AvaTransitionEditorViewModel.h"
#include "ViewModels/AvaTransitionViewModelSharedData.h"

FAvaTransitionActions::FAvaTransitionActions(FAvaTransitionEditorViewModel& InOwner)
	: Owner(InOwner)
{
}

bool FAvaTransitionActions::IsEditMode() const
{
	return !Owner.GetSharedData()->IsReadOnly();
}
