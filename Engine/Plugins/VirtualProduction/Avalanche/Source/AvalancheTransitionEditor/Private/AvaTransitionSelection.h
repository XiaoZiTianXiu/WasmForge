// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"

class FAvaTransitionEditorViewModel;
class FAvaTransitionViewModel;
class IAvaTransitionSelectableExtension;

class FAvaTransitionSelection : public TSharedFromThis<FAvaTransitionSelection>
{
public:
	void SetSelectedItems(TConstArrayView<TSharedPtr<FAvaTransitionViewModel>> InSelectedItems);

	void ClearSelectedItems();

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnSelectionChanged, TConstArrayView<TSharedRef<FAvaTransitionViewModel>>);
	FOnSelectionChanged& OnSelectionChanged()
	{
		return OnSelectionChangedDelegate;
	}

	TConstArrayView<TSharedRef<FAvaTransitionViewModel>> GetSelectedItems() const
	{
		return SelectedViewModels;
	}

private:
	TArray<TSharedRef<FAvaTransitionViewModel>> SelectedViewModels;

	FOnSelectionChanged OnSelectionChangedDelegate;
};
