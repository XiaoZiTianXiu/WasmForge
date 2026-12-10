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
	
class SChooserCreateRowButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SChooserCreateRowButton)
		: _GroupIndex(INDEX_NONE)
	{}
	SLATE_ARGUMENT(TSharedPtr<FChooserTableViewModel>, ViewModel)
	// If set, the button adds rows to the end of this group instead of the end of the table.
	// The menu then has no fallback options.
	SLATE_ARGUMENT(int32, GroupIndex)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SChooserCreateRowButton() override;

 private:
	TSharedPtr<FChooserTableViewModel> ChooserViewModel;
	int32 GroupIndex = INDEX_NONE;
	TSharedRef<SWidget>	MakeCreateRowMenu();
	void AddRow(FInstancedStruct&& NewResult);
};

}
