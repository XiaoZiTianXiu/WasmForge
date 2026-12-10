// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "AvaTransitionMenuContext.generated.h"

class FAvaTransitionEditorViewModel;

UCLASS(MinimalAPI)
class UAvaTransitionMenuContext : public UObject
{
	GENERATED_BODY()

public:
	UAvaTransitionMenuContext() = default;

	TSharedPtr<FAvaTransitionEditorViewModel> GetEditorViewModel() const
	{
		return EditorViewModelWeak.Pin();
	}

	void SetEditorViewModel(const TSharedRef<FAvaTransitionEditorViewModel>& InEditorViewModel)
	{
		EditorViewModelWeak = InEditorViewModel;
	}

private:
	TWeakPtr<FAvaTransitionEditorViewModel> EditorViewModelWeak;
};
