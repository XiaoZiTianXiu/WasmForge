// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/OutlinerPinnedWidget.h"

#include "HierarchyViewerIntefaces.h"
#include "ILevelEditor.h"
#include "ISceneOutliner.h"
#include "LevelEditor.h"
#include "SSceneOutliner.h"
#include "TedsOutlinerHelpers.h"
#include "TedsOutlinerItem.h"
#include "TedsTableViewerUtils.h"
#include "TedsTableViewerWidgetColumns.h"
#include "ActorDesc/TedsActorDescColumns.h"
#include "Columns/SceneOutlinerColumns.h"
#include "Columns/SlateHeaderColumns.h"
#include "Columns/TedsActorWorldPartitionColumns.h"
#include "Columns/TedsOutlinerColumns.h"
#include "Elements/Columns/TypedElementMiscColumns.h"
#include "Compatibility/SceneOutlinerTedsBridge.h"
#include "DataStorage/Features.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Columns/TypedElementHandleColumn.h"
#include "Elements/Columns/TypedElementSelectionColumns.h"
#include "Elements/Framework/TypedElementAttributeBinding.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageCompatibilityInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Widgets/SBoxPanel.h"

#include "Containers/Ticker.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(OutlinerPinnedWidget)

#define LOCTEXT_NAMESPACE "OutlinerPinnedWidget"

namespace UE::Editor::Outliner::Private
{
	// Max time to wait to attempt selecting an actor counterpart
	static constexpr float PendingActorSelectTimeoutSeconds = 2.0f;

	// Resolves any pending desc rows to their loaded actor row, selects that actor row in both the outliner and the typed-element selection
	// set, and drops the row from pending. Stops once the list drains or the timeout elapses
	static void SchedulePendingActorSelections(TArray<RowHandle> PendingSelections, TWeakObjectPtr<UTypedElementSelectionSet> WeakSelectionSet,
		TWeakPtr<SSceneOutliner> WeakOutliner)
	{
		using namespace UE::Editor::DataStorage;

		if (PendingSelections.IsEmpty())
		{
			return;
		}

		TSharedRef<float> ElapsedSeconds = MakeShared<float>(0.0f);

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[PendingSelections = MoveTemp(PendingSelections), WeakSelectionSet, WeakOutliner, ElapsedSeconds](float DeltaTime) mutable -> bool
			{
				*ElapsedSeconds += DeltaTime;

				ICoreProvider* DataStorage = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
				ICompatibilityProvider* CompatibilityProvider = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName);
				if (!DataStorage || !CompatibilityProvider)
				{
					return false;
				}

				const FTypedElementSelectionOptions SelectionOptions = FTypedElementSelectionOptions()
					.SetAllowHidden(true)
					.SetAllowGroups(false)
					.SetWarnIfLocked(false)
					.SetChildElementInclusionMethod(ETypedElementChildInclusionMethod::None);

				UTypedElementSelectionSet* SelectionSet = WeakSelectionSet.Get();
				TSharedPtr<SSceneOutliner> Outliner = WeakOutliner.Pin();
				if (!SelectionSet || !Outliner.IsValid())
				{
					return false;
				}
					
				for (int32 Index = PendingSelections.Num() - 1; Index >= 0; --Index)
				{
					if (const FWorldPartitionHandleColumn* HandleColumn = DataStorage->GetColumn<FWorldPartitionHandleColumn>(PendingSelections[Index]))
					{
						// Not loaded yet, keep waiting until either it shows up or we time out
						if (AActor* LoadedActor = HandleColumn->Handle.GetActor())
						{
							// Actor exists in the world but TEDS hasn't registered its row yet, keep waiting
							const RowHandle ActorRow = CompatibilityProvider->FindRowWithCompatibleObject(LoadedActor);
							if (ActorRow != InvalidRowHandle)
							{
								if (const Compatibility::FTypedElementColumn* ElementHandleColumn = DataStorage->GetColumn<Compatibility::FTypedElementColumn>(ActorRow))
								{
									if (FTypedElementHandle Handle = ElementHandleColumn->Handle)
									{
										SelectionSet->SelectElement(Handle, SelectionOptions);
									}
								}
								if (FSceneOutlinerTreeItemPtr Item = Helpers::GetTreeItemFromRowHandle(DataStorage, Outliner.ToSharedRef(), ActorRow))
								{
									Outliner->AddToSelection({ Item });
								}
								PendingSelections.RemoveAt(Index);
							}
						}
					}
					else
					{
						PendingSelections.RemoveAt(Index);
					}
				}

				return !PendingSelections.IsEmpty() && *ElapsedSeconds < PendingActorSelectTimeoutSeconds;
			}),
			/*InDelay=*/ 0.05f);
	}
} // namespace UE::Editor::Outliner::Private

//
// Factory
//

FOutlinerPinnedWidgetConstructor::FOutlinerPinnedWidgetConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

FText FOutlinerPinnedWidgetConstructor::CreateWidgetDisplayNameText(
	UE::Editor::DataStorage::ICoreProvider* DataStorage, UE::Editor::DataStorage::RowHandle Row) const
{
	return LOCTEXT("SceneOutlinerPinnedColumn", "Pinned");
}

void UOutlinerPinnedFactory::RegisterWidgetConstructors(UE::Editor::DataStorage::ICoreProvider& DataStorage,
	UE::Editor::DataStorage::IUiProvider& DataStorageUi) const
{
	using namespace UE::Editor::DataStorage::Queries;
	DataStorageUi.RegisterWidgetFactory<FOutlinerPinnedWidgetConstructor>(
		DataStorageUi.FindPurpose(IUiProvider::FPurposeInfo("SceneOutliner", "Cell", NAME_None).GeneratePurposeID()),
		TColumn<FWorldPartitionPinnedColumn>());
	DataStorageUi.RegisterWidgetFactory<FOutlinerPinnedHeaderConstructor>(
		DataStorageUi.FindPurpose(IUiProvider::FPurposeInfo("SceneOutliner", "Header", NAME_None).GeneratePurposeID()),
		TColumn<FWorldPartitionPinnedColumn>());
}

TSharedPtr<SWidget> FOutlinerPinnedWidgetConstructor::CreateWidget(UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(STedsPinnedWidget, TargetRow, WidgetRow)
				.ToolTipText(LOCTEXT("SceneOutlinerPinnedToggleTooltip",
					"Toggles Force Load: Keep the selected items loaded in the editor even when they don't overlap a loaded World Partition region."))
		];
}

//
// Header Constructor
//

FOutlinerPinnedHeaderConstructor::FOutlinerPinnedHeaderConstructor()
	: FSimpleWidgetConstructor(StaticStruct())
{
}

TSharedPtr<SWidget> FOutlinerPinnedHeaderConstructor::CreateWidget(UE::Editor::DataStorage::ICoreProvider* DataStorage,
	UE::Editor::DataStorage::IUiProvider* DataStorageUi,
	UE::Editor::DataStorage::RowHandle TargetRow, UE::Editor::DataStorage::RowHandle WidgetRow,
	const UE::Editor::DataStorage::FMetaDataView& Arguments)
{
	DataStorage->AddColumn(WidgetRow, FHeaderWidgetSizeColumn
	{
		.ColumnSizeMode = EColumnSizeMode::Fixed,
		.Width = 24.0f
	});

	return SNew(SImage)
		.DesiredSizeOverride(FVector2D(16.f, 16.f))
		.Image(FAppStyle::Get().GetBrush(TEXT("Icons.Unpinned")))
		.ToolTipText(LOCTEXT("SceneOutlinerPinnedHeaderTooltip", "Force Load"));
}

//
// STedsPinnedWidget
//

void STedsPinnedWidget::Construct(const FArguments&, const RowHandle& InTargetRow, const RowHandle& InWidgetRow)
{
	using namespace UE::Editor::DataStorage;

	TargetRow = InTargetRow;
	WidgetRow = InWidgetRow;

	static const FName NAME_PinnedBrush = TEXT("Icons.Pinned");
	static const FName NAME_UnpinnedBrush = TEXT("Icons.Unpinned");

	FAttributeBinder Binder(InTargetRow, GetDataStorage());

	bIsPinnedAttr = Binder.BindData(&FWorldPartitionPinnedColumn::bIsPinned);
	bIsSelectedAttr = Binder.BindColumnsPresence<FTypedElementSelectionColumn>([](bool bHasColumn) { return bHasColumn; });

	SImage::Construct(
		SImage::FArguments()
		.ColorAndOpacity(this, &STedsPinnedWidget::GetForegroundColor)
		.Image(Binder.BindData(&FWorldPartitionPinnedColumn::bIsPinned,
			[Pinned = FAppStyle::Get().GetBrush(NAME_PinnedBrush),
			Unpinned = FAppStyle::Get().GetBrush(NAME_UnpinnedBrush)]
			(const bool& bIsPinned) -> const FSlateBrush*
			{
				return bIsPinned ? Pinned : Unpinned;
			}))
	);
}

FReply STedsPinnedWidget::HandleClick()
{
	using namespace UE::Editor::DataStorage;

	const bool bNewPinnedState = !bIsPinnedAttr.Get();

	TArray<RowHandle> SelectedRows;
	GetSelectedRows(SelectedRows);

	TArray<RowHandle> RowsToToggle;
	if (SelectedRows.Contains(TargetRow))
	{
		RowsToToggle = MoveTemp(SelectedRows);
	}
	else
	{
		RowsToToggle.Add(TargetRow);
	}
	
	TArray<RowHandle> ChangedRows;
	ChangedRows.Reserve(RowsToToggle.Num());
	for (const RowHandle Row : RowsToToggle)
	{
		if (SetIsPinned(Row, bNewPinnedState))
		{
			ChangedRows.Add(Row);
		}
	}

	ICoreProvider* DataStorage = GetDataStorage();
	UTypedElementSelectionSet* Set = GetSelectionSet();
	if (DataStorage && Set)
	{
		if (const FSceneOutlinerColumn* OutlinerColumn = DataStorage->GetColumn<FSceneOutlinerColumn>(WidgetRow))
		{
			const TSharedPtr<ISceneOutliner> OutlinerPtr = OutlinerColumn->Outliner.Pin();
			if (const TSharedPtr<SSceneOutliner> SceneOutlinerPtr = StaticCastSharedPtr<SSceneOutliner>(OutlinerPtr); SceneOutlinerPtr.IsValid())
			{
				ICompatibilityProvider* CompatibilityProvider = GetMutableDataStorageFeature<ICompatibilityProvider>(CompatibilityFeatureName);
				const TSharedRef<ISceneOutliner> OutlinerRef = OutlinerPtr.ToSharedRef();
				const FTypedElementSelectionOptions SelectionOptions = FTypedElementSelectionOptions()
					.SetAllowHidden(true)
					.SetAllowGroups(false)
					.SetWarnIfLocked(false)
					.SetChildElementInclusionMethod(ETypedElementChildInclusionMethod::None);

				TArray<FSceneOutlinerTreeItemPtr> ItemsToDeselect;
				TArray<FSceneOutlinerTreeItemPtr> ItemsToSelect;
				TArray<RowHandle> PendingActorSelections;
				ItemsToDeselect.Reserve(ChangedRows.Num());
				ItemsToSelect.Reserve(ChangedRows.Num());
				PendingActorSelections.Reserve(ChangedRows.Num());

				auto DeselectRow = [&](RowHandle InRow)
					{
						if (FSceneOutlinerTreeItemPtr Item = UE::Editor::Outliner::Helpers::GetTreeItemFromRowHandle(DataStorage, OutlinerRef, InRow))
						{
							ItemsToDeselect.Add(MoveTemp(Item));
						}
						if (const Compatibility::FTypedElementColumn* RowElement = DataStorage->GetColumn<Compatibility::FTypedElementColumn>(InRow))
						{
							Set->DeselectElement(RowElement->Handle, SelectionOptions);
						}
					};

				// Unpin
				if (!bNewPinnedState)
				{
					for (const RowHandle Row : ChangedRows)
					{
						DeselectRow(Row);
					}
				}
				// Pin, if it is an unloaded actor, find the loaded actor and schedule a ticker to select its actor counterpart
				else if (CompatibilityProvider)
				{
					for (const RowHandle Row : ChangedRows)
					{
						RowHandle LoadedActorRow = Row;
						if (const FWorldPartitionHandleColumn* HandleColumn = DataStorage->GetColumn<FWorldPartitionHandleColumn>(Row))
						{
							AActor* LoadedActor = HandleColumn->Handle.GetActor();
							if (!LoadedActor)
		{
								// Desc not loaded yet,drop it from the selection and queue the loaded actor counterpart
								DeselectRow(Row);
								PendingActorSelections.Add(Row);
								continue;
							}
							if (const RowHandle ResolvedRow = CompatibilityProvider->FindRowWithCompatibleObject(LoadedActor);
								ResolvedRow != InvalidRowHandle)
							{
								LoadedActorRow = ResolvedRow;
		}
	}

						// If the loaded actor lives on a different row than the one we toggled, drop the original desc row from the selection first
						if (LoadedActorRow != Row)
						{
							DeselectRow(Row);
						}

						// Select Loaded Actor Row
						if (FSceneOutlinerTreeItemPtr Item = UE::Editor::Outliner::Helpers::GetTreeItemFromRowHandle(DataStorage, OutlinerRef, LoadedActorRow))
						{
							ItemsToSelect.Add(MoveTemp(Item));
						}
						if (const Compatibility::FTypedElementColumn* RowElement = DataStorage->GetColumn<Compatibility::FTypedElementColumn>(LoadedActorRow))
						{
							Set->SelectElement(RowElement->Handle, SelectionOptions);
						}
					}
				}

				if (!ItemsToDeselect.IsEmpty())
				{
					SceneOutlinerPtr->RemoveFromSelection(ItemsToDeselect);
				}
				if (!ItemsToSelect.IsEmpty())
				{
					SceneOutlinerPtr->AddToSelection(ItemsToSelect);
				}
				if (!PendingActorSelections.IsEmpty())
	{
					UE::Editor::Outliner::Private::SchedulePendingActorSelections(MoveTemp(PendingActorSelections), Set, SceneOutlinerPtr.ToWeakPtr());
				}
			}
		}
	}

	return FReply::Handled();
}

FReply STedsPinnedWidget::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	return HandleClick();
}

FReply STedsPinnedWidget::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return HandleClick().PreventThrottling();
	}
	return FReply::Unhandled();
}

FSlateColor STedsPinnedWidget::GetForegroundColor() const
{
	if (!bIsPinnedAttr.Get() && !IsHovered() && !bIsSelectedAttr.Get())
	{
		return FLinearColor::Transparent;
	}

	return IsHovered() ? FSlateColor::UseForeground() : FSlateColor::UseSubduedForeground();
}

bool STedsPinnedWidget::SetIsPinned(RowHandle InRow, bool bPinned)
{
	using namespace UE::Editor::DataStorage;

	ICoreProvider* DataStorage = GetDataStorage();
	if (!DataStorage)
	{
		return false;
	}

	const RowHandle ParentRow = TableViewerUtils::GetTableViewerUiRow(DataStorage, WidgetRow);

	if (const FHierarchyViewerDataColumn* DataColumn = DataStorage->GetColumn<FHierarchyViewerDataColumn>(ParentRow))
	{
		if (const TSharedPtr<IHierarchyViewerDataInterface> DataInterface = DataColumn->HierarchyData.Pin())
		{
			return SetPinned_Recursive(*DataStorage, InRow, DataInterface, bPinned);
		}
	}

	if (TSharedPtr<ISceneOutlinerTreeItem> RowTreeItem = GetTreeItem(InRow))
	{
		return SetPinned_Recursive(*DataStorage, RowTreeItem, bPinned);
	}
	return CommitPinnedState(*DataStorage, InRow, bPinned);
}

bool STedsPinnedWidget::CommitPinnedState(UE::Editor::DataStorage::ICoreProvider& DataStorage, RowHandle Row, bool bPinned)
{
	bool bChanged = false;
	if (UE::Editor::DataStorage::FWorldPartitionPinnedColumn* PinnedColumn = DataStorage.GetColumn<UE::Editor::DataStorage::FWorldPartitionPinnedColumn>(Row))
	{
		if(PinnedColumn->bIsPinned != bPinned)
		{
			PinnedColumn->bIsPinned = bPinned;
			bChanged = true;
		}
	}
	DataStorage.AddColumn<FTypedElementSyncBackToWorldTag>(Row);
	return bChanged;
}

bool STedsPinnedWidget::SetPinned_Recursive(UE::Editor::DataStorage::ICoreProvider& DataStorage, RowHandle Row,
	TSharedPtr<UE::Editor::DataStorage::IHierarchyViewerDataInterface> HierarchyData, bool bPinned)
{
	using namespace UE::Editor::DataStorage;

	FRowHandleArray Rows;
	HierarchyData->WalkDepthFirst(DataStorage, Row,
		[&Rows](const ICoreProvider&, RowHandle, RowHandle Target)
		{
			Rows.Add(Target);
		});

	bool bPinnedChanged = false;
	for (RowHandle ChildRow : Rows.GetRows())
	{
		bPinnedChanged |= CommitPinnedState(DataStorage, ChildRow, bPinned);
	}
	return bPinnedChanged;
}

bool STedsPinnedWidget::SetPinned_Recursive(UE::Editor::DataStorage::ICoreProvider& DataStorage, FSceneOutlinerTreeItemPtr TreeItem, bool bPinned)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::Outliner;

	if (!TreeItem.IsValid())
	{
		return false;
	}

	bool bPinnedChanged = false;
	if (FTedsOutlinerTreeItem* TedsItem = TreeItem->CastTo<FTedsOutlinerTreeItem>())
	{
		bPinnedChanged |= CommitPinnedState(DataStorage, TedsItem->GetRowHandle(), bPinned);
	}

	for (const auto& ChildTreeItemPtr : TreeItem->GetChildren())
	{
		if (TSharedPtr<ISceneOutlinerTreeItem> ChildTreeItem = ChildTreeItemPtr.Pin())
		{
			bPinnedChanged |= SetPinned_Recursive(DataStorage, ChildTreeItem, bPinned);
		}
	}
	return bPinnedChanged;
}

FSceneOutlinerTreeItemPtr STedsPinnedWidget::GetTreeItem(RowHandle InRow) const
{
	using namespace UE::Editor::DataStorage;

	ICoreProvider* DataStorage = GetDataStorage();
	if (!DataStorage)
	{
		return nullptr;
	}

	const FSceneOutlinerColumn* OutlinerColumn = DataStorage->GetColumn<FSceneOutlinerColumn>(WidgetRow);
	if (!OutlinerColumn)
	{
		return nullptr;
	}

	TSharedPtr<ISceneOutliner> Outliner = OutlinerColumn->Outliner.IsValid() ? OutlinerColumn->Outliner.Pin() : nullptr;
	if (!Outliner.IsValid())
	{
		return nullptr;
	}

	return UE::Editor::Outliner::Helpers::GetTreeItemFromRowHandle(DataStorage, Outliner.ToSharedRef(), InRow);
}

void STedsPinnedWidget::GetSelectedRows(TArray<RowHandle>& OutSelectedRows) const
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	if (ICoreProvider* DataStorage = GetDataStorage())
	{
		if (const FTypedElementSelectionColumn* SelectionColumn = DataStorage->GetColumn<FTypedElementSelectionColumn>(TargetRow))
		{
			FName SelectionSet = SelectionColumn->SelectionSet;

			static QueryHandle AllSelectedItemsQuery =
				DataStorage->RegisterQuery(
					Select()
						.ReadOnly<FTypedElementSelectionColumn>()
					.Where()
					.Compile());

			DataStorage->RunQuery(AllSelectedItemsQuery,
				CreateDirectQueryCallbackBinding([&OutSelectedRows, SelectionSet](const IDirectQueryContext&, RowHandle Row, const FTypedElementSelectionColumn& InSelectionColumn)
				{
					if (InSelectionColumn.SelectionSet == SelectionSet)
					{
						OutSelectedRows.Add(Row);
					}
				}));
		}
	}
}

FName STedsPinnedWidget::GetSelectionSetName() const
{
	if (UE::Editor::DataStorage::ICoreProvider* DataStorage = GetDataStorage())
	{
		if (const FTypedElementSelectionColumn* SelectionColumn = DataStorage->GetColumn<FTypedElementSelectionColumn>(TargetRow))
		{
			return SelectionColumn->SelectionSet;
		}
	}
	return NAME_None;
}

UTypedElementSelectionSet* STedsPinnedWidget::GetSelectionSet() const
{
	if (const FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor")))
	{
		if (const TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule->GetLevelEditorInstance().Pin())  
		{
			UTypedElementSelectionSet* Set = LevelEditor->GetMutableElementSelectionSet();       
			if (Set && Set->GetNameForTedsIntegration() == GetSelectionSetName())
			{
				return Set;
			}
		}
	}
	return nullptr;
}

UE::Editor::DataStorage::ICoreProvider* STedsPinnedWidget::GetDataStorage()
{
	using namespace UE::Editor::DataStorage;
	return GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
}

#undef LOCTEXT_NAMESPACE
