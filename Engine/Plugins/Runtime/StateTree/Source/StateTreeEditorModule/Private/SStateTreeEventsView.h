// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class FStateTreeViewModel;
class FUICommandList;
class UStateTreeState;
struct FPropertyChangedEvent;
struct FPropertyChangedChainEvent;

namespace UE::StateTree::Editor
{
	enum class EEventSource : uint8
	{
		EnterCondition,
		Transition,
	};

	struct FEventViewItem
	{
		TWeakObjectPtr<UStateTreeState> State;
		FGuid EventID;
		EEventSource Source = EEventSource::EnterCondition;
	};

	class SEventsView : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SEventsView) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, TSharedRef<FStateTreeViewModel> InStateTreeViewModel);
		virtual ~SEventsView() override;

	private:
		void RefreshItems();
		TSharedRef<ITableRow> GenerateRow(TSharedPtr<FEventViewItem> Item, const TSharedRef<STableViewBase>& OwnerTable);

		void HandleModelAssetChanged();
		void HandleModelStatesChanged(const TSet<UStateTreeState*>& AffectedStates, const FPropertyChangedEvent& PropertyChangedEvent);

		TSharedPtr<FStateTreeViewModel> StateTreeViewModel;
		TArray<TSharedPtr<FEventViewItem>> Items;
		TSharedPtr<SListView<TSharedPtr<FEventViewItem>>> ListView;
	};
}

