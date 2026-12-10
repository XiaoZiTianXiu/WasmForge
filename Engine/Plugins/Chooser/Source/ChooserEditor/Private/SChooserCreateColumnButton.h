// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Framework/Commands/UICommandList.h"
#include "SChooserTableRow.h"
#include "ChooserTableEditor.h"

class SPositiveActionButton;

namespace UE::ChooserEditor
{
	
class SChooserCreateColumnButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SChooserCreateColumnButton)
	{}
	SLATE_ARGUMENT(TSharedPtr<FChooserTableViewModel>, ViewModel)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SChooserCreateColumnButton() override;

 private:
	TSharedPtr<FChooserTableViewModel> ChooserViewModel;
	TSharedRef<SWidget>	MakeCreateColumnMenu();
};

}
