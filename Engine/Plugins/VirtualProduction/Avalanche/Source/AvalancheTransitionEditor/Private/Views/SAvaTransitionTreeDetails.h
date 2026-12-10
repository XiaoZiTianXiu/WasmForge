// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class FAvaTransitionEditorViewModel;
class IDetailsView;

class SAvaTransitionTreeDetails : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaTransitionTreeDetails){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAvaTransitionEditorViewModel>& InEditorViewModel);

	virtual ~SAvaTransitionTreeDetails() override;

private:
	void Refresh();

	TWeakPtr<FAvaTransitionEditorViewModel> EditorViewModelWeak;

	TSharedPtr<IDetailsView> DetailsView;

	FDelegateHandle OnRefreshHandle;
};
