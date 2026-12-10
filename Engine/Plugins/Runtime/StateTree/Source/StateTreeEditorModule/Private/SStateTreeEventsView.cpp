// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SStateTreeEventsView.h"
#include "StateTreeEditorStyle.h"
#include "StateTreeViewModel.h"
#include "StateTreeState.h"
#include "StateTreeEditorData.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "StateTreeEventsView"

namespace UE::StateTree::Editor::EventsViewColumns
{
	static const FName EventTagColumn = FName("EventTag");
	static const FName PayloadColumn = FName("Payload");
	static const FName TypeColumn = FName("Type");
}

namespace UE::StateTree::Editor::Private
{
	class SViewRow : public SMultiColumnTableRow<TSharedPtr<FEventViewItem>>
	{
	public:
		SLATE_BEGIN_ARGS(SViewRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& Args, TSharedPtr<FEventViewItem> InItem, TSharedPtr<FStateTreeViewModel> InStateTreeViewModel, const TSharedRef<STableViewBase>& InOwnerTableView)
		{
			Item = InItem;
			StateTreeViewModel = InStateTreeViewModel;

			SMultiColumnTableRow<TSharedPtr<FEventViewItem>>::Construct(
				FSuperRowType::FArguments()
				.Padding(1.0f),
				InOwnerTableView
			);
		}

		virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
		{
			TSharedPtr<SWidget> InnerWidget;

			if (ColumnName == UE::StateTree::Editor::EventsViewColumns::EventTagColumn)
			{
				InnerWidget = SNew(STextBlock)
					.Text(this, &SViewRow::GetEventTagText);
			}
			else if (ColumnName == UE::StateTree::Editor::EventsViewColumns::PayloadColumn)
			{
				InnerWidget = SNew(STextBlock)
					.Text(this, &SViewRow::GetPayloadText);
			}
			else if (ColumnName == UE::StateTree::Editor::EventsViewColumns::TypeColumn)
			{
				FText Text;
				switch (Item->Source)
				{
				case EEventSource::EnterCondition:
					Text = LOCTEXT("SourceEnterCondition", "Enter");
					break;
				case EEventSource::Transition:
					Text = LOCTEXT("SourceTransition", "Transition");
					break;
				default:
					ensureMsgf(false, TEXT("Unsupported type"));
					Text = LOCTEXT("SourceUnknown", "Unknown");
					break;
				}

				InnerWidget = SNew(STextBlock)
					.Text(Text);
			}

			if (InnerWidget)
			{
				return SNew(SButton)
					.ButtonStyle(FAppStyle::Get(), "SimpleButton")
					.ContentPadding(FMargin(0.f, 0.f))
					.ToolTipText(this, &SViewRow::GetRowTooltip)
					.OnClicked(this, &SViewRow::OnRowClicked)
					[
						InnerWidget.ToSharedRef()
					];
			}

			ensureMsgf(false, TEXT("Unsupported column"));
			return SNullWidget::NullWidget;
		}

		FReply OnRowClicked()
		{
			TArray<TWeakObjectPtr<UStateTreeState>> SelectedStates;
			SelectedStates.Add(Item->State);
			StateTreeViewModel->SetSelection(SelectedStates);
			StateTreeViewModel->BringNodeToFocus(Item->State.Get(), Item->EventID);
			return FReply::Handled();
		}

		FText GetEventTagText() const
		{
			const FStateTreeEventDesc& Event = GetEventDescription();
			return FText::FromString(Event.Tag.IsValid() ? Event.Tag.ToString() : TEXT("(any)"));
		}

		FText GetPayloadText() const
		{
			const FStateTreeEventDesc& Event = GetEventDescription();
			return Event.PayloadStruct ? FText::FromName(Event.PayloadStruct->GetFName()) : LOCTEXT("NoPayload", "(None)");
		}

		FText GetRowTooltip() const
		{
			UStateTreeState* State = Item->State.Get();
			return FText::Format(
				LOCTEXT("SelectEventTooltip", "Click to select state '{0}' and highlight this event"),
				FText::FromString(State != nullptr ? State->Name.ToString() : TEXT("(global)")));
		}

		const FStateTreeEventDesc& GetEventDescription() const
		{
			static const FStateTreeEventDesc Default;
			const UStateTreeState* State = Item->State.Get();
			if (State == nullptr)
			{
				return Default;
			}

			if (Item->Source == EEventSource::EnterCondition)
			{
				return State->RequiredEventToEnter;
			}
			else
			{
				ensure(Item->Source == EEventSource::Transition);

				for (const FStateTreeTransition& Transition : State->Transitions)
				{
					const FGuid EventID = Transition.GetEventID();
					if (EventID == Item->EventID)
					{
						return Transition.RequiredEvent;
					}
				}
			}

			return Default;
		}

	private:
		TSharedPtr<FEventViewItem> Item;
		TSharedPtr<FStateTreeViewModel> StateTreeViewModel;
	};
} // namespace UE::StateTree::Editor::Private

namespace UE::StateTree::Editor
{
	void SEventsView::Construct(const FArguments& InArgs, TSharedRef<FStateTreeViewModel> InStateTreeViewModel)
	{
		StateTreeViewModel = InStateTreeViewModel;

		StateTreeViewModel->GetOnAssetChanged().AddSP(this, &SEventsView::HandleModelAssetChanged);
		StateTreeViewModel->GetOnStatesChanged().AddSP(this, &SEventsView::HandleModelStatesChanged);

		ChildSlot
		[
			SAssignNew(ListView, SListView<TSharedPtr<FEventViewItem>>)
			.ListItemsSource(&Items)
			.OnGenerateRow(this, &SEventsView::GenerateRow)
			.SelectionMode(ESelectionMode::Single)
			.HeaderRow(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(EventsViewColumns::EventTagColumn)
					.DefaultLabel(LOCTEXT("EventTagHeader", "Event Tag"))
					.FillWidth(2.0f)
				+ SHeaderRow::Column(EventsViewColumns::PayloadColumn)
					.DefaultLabel(LOCTEXT("PayloadHeader", "Payload"))
					.FillWidth(2.0f)
				+ SHeaderRow::Column(EventsViewColumns::TypeColumn)
					.DefaultLabel(LOCTEXT("TypeHeader", "Source"))
					.FixedWidth(80.0f)
			)
		];

		RefreshItems();
	}

	SEventsView::~SEventsView()
	{
		if (StateTreeViewModel)
		{
			StateTreeViewModel->GetOnAssetChanged().RemoveAll(this);
			StateTreeViewModel->GetOnStatesChanged().RemoveAll(this);
		}
	}

	void SEventsView::RefreshItems()
	{
		// Build the list of the previous items.
		TMap<FGuid, TSharedPtr<FEventViewItem>> PreviousItems;
		PreviousItems.Reserve(Items.Num());
		for (const TSharedPtr<FEventViewItem>& Item : Items)
		{
			PreviousItems.Add(Item->EventID, Item);
		}
		
		TArray<TSharedPtr<FEventViewItem>> NewItems;
		NewItems.Reserve(Items.Num());

		// Build the list of the previous items keeping the previous items. Keep the same order.
		bool bUpdated = false;
		const UStateTreeEditorData* EditorData = StateTreeViewModel->GetStateTreeEditorData();
		if (EditorData)
		{
			auto AddItem = [&PreviousItems, &NewItems, &bUpdated](const FGuid& EventID, TNotNull<UStateTreeState*> State, EEventSource EventSource)
				{
					TSharedPtr<FEventViewItem>* FoundItem = PreviousItems.Find(EventID);
					if (FoundItem == nullptr)
					{
						TSharedPtr<FEventViewItem> Item = MakeShared<FEventViewItem>();
						Item->Source = EventSource;
						Item->State = State;
						Item->EventID = EventID;

						NewItems.Add(Item);
						bUpdated = true;
					}
					else
					{
						NewItems.Add(*FoundItem);
						PreviousItems.Remove(EventID);
					}
				};
				
			EditorData->VisitHierarchy([&AddItem](UStateTreeState& State, UStateTreeState*) -> EStateTreeVisitor
			{
				if (State.bHasRequiredEventToEnter)
				{
					AddItem(State.GetEventID(), &State, EEventSource::EnterCondition);
				}

				for (const FStateTreeTransition& Transition : State.Transitions)
				{
					if (Transition.Trigger == EStateTreeTransitionTrigger::OnEvent)
					{
						AddItem(Transition.GetEventID(), &State, EEventSource::Transition);
					}
				}

				return EStateTreeVisitor::Continue;
			});
		}

		// Removed event
		bUpdated = bUpdated || PreviousItems.Num() != 0;
		
		Items = MoveTemp(NewItems);

		if (ListView && bUpdated)
		{
			ListView->RequestListRefresh();
		}
	}

	TSharedRef<ITableRow> SEventsView::GenerateRow(TSharedPtr<FEventViewItem> Item, const TSharedRef<STableViewBase>& OwnerTable)
	{
		return SNew(Private::SViewRow, Item, StateTreeViewModel, OwnerTable);
	}

	void SEventsView::HandleModelAssetChanged()
	{
		RefreshItems();
	}

	void SEventsView::HandleModelStatesChanged(const TSet<UStateTreeState*>& AffectedStates, const FPropertyChangedEvent& PropertyChangedEvent)
	{
		RefreshItems();
	}
}

#undef LOCTEXT_NAMESPACE
