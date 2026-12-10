// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "DataStorage/Handles.h"
#include "Framework/Views/ITypedTableView.h"
#include "Templates/SharedPointerFwd.h"
#include "Textures/SlateIcon.h"
#include "Widgets/SCompoundWidget.h"

class SDockTab;
class SWindow;

namespace UE::Editor::DataStorage::Debug::QueryEditor
{
	class SHierarchyComboWidget;
	class SResultsView;
	class FTedsQueryEditorModel;
	class SQueryEditorWidget : public SCompoundWidget
	{
	public:

		SLATE_BEGIN_ARGS(SQueryEditorWidget) 
		{
		}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, FTedsQueryEditorModel& QueryEditorModel);

		// Forwards to SResultsView::NavigateToRow so external callers can drive the
		// embedded breadcrumb navigator without reaching into the results view.
		void NavigateToRow(RowHandle Row) const;

		/**
		 * Wrapper class for a combo item in the dropdown selection
		 */
		struct ColumnComboItem;

	private:

		TSharedRef<SWidget> CreateToolbar();
		TSharedRef<SWidget> GetViewModesMenuWidget();
		FText GetCurrentViewModeText() const;
		static FText GetViewModeAsText(ETableViewMode::Type InViewMode);
		FSlateIcon GetCurrentViewModeIcon() const;
		static FSlateIcon GetViewModeAsIcon(ETableViewMode::Type InViewMode);
		
	private:
		
		FTedsQueryEditorModel* Model = nullptr;
		TArray<TSharedPtr<ColumnComboItem>> ComboItems;
		TSharedPtr<SResultsView> ResultsView;
		TSharedPtr<SHierarchyComboWidget> HierarchyComboWidget;
	};
}

