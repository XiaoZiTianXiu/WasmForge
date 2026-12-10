// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SLayerStack.h"

#include "Widgets/LayerStackListItems.h"
#include "UAFLayerStack.h"
#include "IWorkspaceEditor.h"
#include "UncookedOnlyUtils.h"
#include "UAFLayerStack_EditorData.h"
#include "Layers/UAFLayer.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "UAFLayeringStyle.h"
#include "LayeringUncookedOnlyTypes.h"
#include "ScopedTransaction.h"
#include "Layers/LayeringEditorUtils.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "Layers/UAFLayerDefaultBlendProvider.h"
#include "Layers/UAFLayerContentProviderBase.h"
#include "Layers/UAFLayerBlendProviderBase.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Styling/StyleColors.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Modules/ModuleManager.h"
#include "Framework/Application/SlateApplication.h"
#include "StructViewerModule.h"

#define LOCTEXT_NAMESPACE "FUAFLayerStackWidget"

namespace UE::UAF::Layering
{

void SLayerStack::PrivateRegisterAttributes(FSlateAttributeInitializer&)
{
}

bool FLayerProviderStructFilter::IsStructAllowed(const FStructViewerInitializationOptions&, const UScriptStruct* InStruct, TSharedRef<FStructViewerFilterFuncs>)
{
	return BaseStruct != nullptr && LayeringEditor::FUAFLayeringEditorUtils::IsProviderTypeOfferedOnLayer(InStruct, BaseStruct, bIsBaseLayer);
}

void SLayerStack::Construct(const FArguments& InArgs)
{
	// args
	LayerStack = InArgs._LayerStack;
	WeakWorkspaceEditor = InArgs._WorkspaceEditor;
	ensure(LayerStack.IsValid());

	UUAFLayerStack_EditorData* EditorData = GetEditorData();
	if (EditorData)
	{
		EditorData->OnLayerLayoutChanged.AddSP(this, &SLayerStack::OnLayerLayoutChanged);
		EditorData->OnLayerSelectionChanged.AddSP(this, &SLayerStack::OnLayerSelectionChanged);
		EditorData->OnNewLayerAdded.AddSP(this, &SLayerStack::OnNewLayerAdded);
	}
	
	CacheLayersForList();

	// make commands for context menu
	CommandList = MakeShareable(new FUICommandList);

	// widget content
	ChildSlot
	[
		SNew(SBorder)
		.Padding(10.0f)
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("LayerStack.OuterBorder")))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.FillContentHeight(1.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Fill)
				[
					SNew(SBorder)
					.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("LayerStack.InnerBorder")))
				]
				+ SOverlay::Slot()
				.Padding(10.0f)
				[
					// The asset drop zone is generated as the last row of the list, so it scrolls together with the layers.
					SAssignNew(LayerListView, SListView<TSharedPtr<FLayerStackListItem>>)
					.ListViewStyle(FUAFLayeringStyle::Get(), "LayerStack.ListView")
					.ListItemsSource(&CachedListItems)
					.OnGenerateRow(this, &SLayerStack::GenerateListRow)
					.OnIsSelectableOrNavigable_Lambda([](TSharedPtr<FLayerStackListItem> Item)
						{
							return Item->IsSelectableOrNavigable();
						})
					.ClearSelectionOnClick(true)
					.SelectionMode(ESelectionMode::Single)
					.OnSelectionChanged(this, &SLayerStack::OnListSelectionChanged)
					.OnContextMenuOpening(this, &SLayerStack::OnConstructContextMenu)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.VAlign(VAlign_Bottom)
			.Padding(0.0f, 20.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				.HAlign(HAlign_Left)
				[
					SNew(SBorder)
					.Padding(10.0f)
					.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("LayerStack.InnerBorder")))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SBorder)
							.VAlign(VAlign_Center)
							.HAlign(HAlign_Center)
							.Padding(10.0f)
							.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.Background")))
							[
								SNew(SImage)
								.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.PoseIconBig")))
							]
						]
						+ SHorizontalBox::Slot()
						.Padding(10.0f, 10.0f)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							[
								SNew(STextBlock)
								.Text(LOCTEXT("FinalCachedPoseLabel", "Layer Stack Output Pose"))
								.ToolTipText(LOCTEXT("FinalCachedPoseTooltip", "Set this to cache the final output pose of the whole layer stack"))
							]
						]
					]
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SBox)
					.Visibility_Lambda([this]()
						{
							return IsListScrollbarNeeded() ? EVisibility::Visible : EVisibility::Collapsed;
						})
					[
						CreateAddLayerButton(EditorData)
					]
				]
				+ SOverlay::Slot()
				.VAlign(VAlign_Bottom)
				.HAlign(HAlign_Right)
				[
					SNew(SButton)
					.Text(FText::FromString(TEXT("Show Graph")))
					.Visibility_Lambda([EditorData]()
						{
							if (EditorData && EditorData->GetGenerationMode() == ELayerDataGenerationMode::AnimNodeOnly)
							{
								return EVisibility::Collapsed;
							}
							return EVisibility::Visible;
						})
					.OnClicked_Lambda([EditorData]()
						{
							if (EditorData && EditorData->CreatedGraph.IsValid())
							{
								UE::UAF::UncookedOnly::FUtils::OpenProgrammaticGraphs(EditorData, {EditorData->CreatedGraph.Get()});
							}

							return FReply::Handled();
						})
				]
			]
		]
	];
}

SLayerStack::~SLayerStack()
{
	LayerListView->ClearItemsSource();
	CachedListItems.Empty();
}

FReply SLayerStack::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Delete)
	{
		// Removes the selected layer in the layer stack, unless it is the base layer
		UUAFLayerStack_EditorData* EditorData = GetEditorData();
		UUAFLayer* SelectedLayer = GetSelectedLayer();
		if (EditorData && SelectedLayer && !EditorData->IsBaseLayer(SelectedLayer))
		{
			EditorData->RemoveLayer(SelectedLayer);
			return FReply::Handled();
		}
	}

	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SLayerStack::RefreshListView() const
{
	if (LayerListView.IsValid())
	{
		LayerListView->RequestListRefresh();
	}
}

UUAFLayerStack_EditorData* SLayerStack::GetEditorData() const
{
	if (!LayerStack.IsValid())
	{
		return nullptr;
	}

	return UE::UAF::UncookedOnly::FUtils::GetEditorData<UUAFLayerStack_EditorData>(LayerStack.Get());
}

bool SLayerStack::IsLayerSelected(const UUAFLayer* InLayer) const
{
	return InLayer && GetSelectedLayer() == InLayer;
}

bool SLayerStack::IsListScrollbarNeeded() const
{
	return LayerListView.IsValid() && LayerListView->IsScrollbarNeeded();
}

void SLayerStack::OnListSelectionChanged(TSharedPtr<FLayerStackListItem> SelectedItem, ESelectInfo::Type SelectInfo) const
{
	if (TSharedPtr<UE::Workspace::IWorkspaceEditor> SharedWorkspaceEditor = WeakWorkspaceEditor.Pin())
	{
		if (UUAFLayer* SelectedLayer = SelectedItem.IsValid() ? SelectedItem->GetLayer() : nullptr)
		{
			SharedWorkspaceEditor->SetDetailsObjects({ SelectedLayer });
		}
		else
		{
			SharedWorkspaceEditor->SetDetailsObjects({ LayerStack.Get() });
			LayerListView->ClearSelection();
		}
	}
}

TSharedRef<ITableRow> SLayerStack::GenerateListRow(TSharedPtr<FLayerStackListItem> Item, const TSharedRef<STableViewBase>& OwnerTable) const
{
	return Item->GenerateRow(OwnerTable, SharedThis(this));
}

TSharedPtr<SWidget> SLayerStack::OnConstructContextMenu() const
{
	UUAFLayer* SelectedLayer = GetSelectedLayer();
	if (!SelectedLayer)
	{
		return SNullWidget::NullWidget;
	}

	UUAFLayerStack_EditorData* EditorData = GetEditorData();
	if (!EditorData)
	{
		return SNullWidget::NullWidget;
	}

	const int32 LayerIndex = EditorData->GetIndexForLayer(SelectedLayer);
	const int32 NumLayers = EditorData->GetNumLayers();
	const bool bIsBaseLayer = EditorData->IsBaseLayer(SelectedLayer);
	
	constexpr bool bShouldCloseWindowAfterMenuSelection = true;
	FMenuBuilder MenuBuilder(bShouldCloseWindowAfterMenuSelection, CommandList);
	MenuBuilder.BeginSection("LayerStackLayout", LOCTEXT("LayerStackLayoutLabel", "Layer Stack Layout"));
	{
		const bool bCanMoveLayerUp = LayerIndex > 1;
		const bool bCanMoveLayerDown = LayerIndex > 0 && LayerIndex < NumLayers - 1;

		if (bCanMoveLayerUp)
		{
			MenuBuilder.AddMenuEntry(
			LOCTEXT("MoveLayerUpLabel", "Move Layer Up"),
			LOCTEXT("MoveLayerUpTooltip", "Moves layer up in the execution order."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([EditorData, SelectedLayer, this]()
				{
					EditorData->MoveLayerUp(SelectedLayer);
				})),
			NAME_None,
			EUserInterfaceActionType::Button);
		}
		
		if (bCanMoveLayerDown)
		{
			MenuBuilder.AddMenuEntry(
			LOCTEXT("MoveLayerDownLabel", "Move Layer Down"),
			LOCTEXT("MoveLayerDownTooltip", "Moves layer down in the execution order."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([EditorData, SelectedLayer, this]()
				{
					EditorData->MoveLayerDown(SelectedLayer);
				})),
			NAME_None,
			EUserInterfaceActionType::Button);
		}
	}
	MenuBuilder.EndSection();

	MenuBuilder.BeginSection("LayerOperation", LOCTEXT("LayerOperationLabel", "Layer Operations"));
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("RenameLayerLabel", "Rename Layer"),
			LOCTEXT("RenameLayerTooltip", "Renames the selected layer."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([SelectedLayer]()
				{
					if (SelectedLayer)
					{
						SelectedLayer->RequestRename();
					}
				})),
			NAME_None,
			EUserInterfaceActionType::Button);
	
		if (!bIsBaseLayer)
		{
			if (SelectedLayer->GetLayerState() == EUAFLayerState::Disabled)
			{
				MenuBuilder.AddMenuEntry(
				LOCTEXT("EnableLayerLabel", "Enable Layer"),
				LOCTEXT("EnableLayerTooltip", "Enables the selected layer."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([EditorData, SelectedLayer]()
					{
						EditorData->SetLayerState(SelectedLayer, EUAFLayerState::Enabled);
					})),
				NAME_None,
				EUserInterfaceActionType::Button);
			}
			else
			{
				MenuBuilder.AddMenuEntry(
				LOCTEXT("DisableLayerLabel", "Disable Layer"),
				LOCTEXT("DisableLayerTooltip", "Disables the selected layer."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([EditorData, SelectedLayer]()
					{
						EditorData->SetLayerState(SelectedLayer, EUAFLayerState::Disabled);
					})),
				NAME_None,
				EUserInterfaceActionType::Button);
			}
		
			MenuBuilder.AddMenuEntry(
				LOCTEXT("DeleteLayerLabel", "Remove Layer"),
				LOCTEXT("DeleteLayerTooltip", "Removes the selected layer."),
				FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([EditorData, SelectedLayer]()
					{
						EditorData->RemoveLayer(SelectedLayer);
					})),
				NAME_None,
				EUserInterfaceActionType::Button);
		
		}
	}
	MenuBuilder.EndSection();


	// Context menu entry to change a layers providers.
	MenuBuilder.BeginSection("LayerProviders", LOCTEXT("LayerProvidersLabel", "Layer Providers"));
	
	MenuBuilder.AddSubMenu(
		LOCTEXT("ContentProviderTypeLabel", "Content Type"),
		LOCTEXT("ContentProviderTypeTooltip", "Changes the content provider type of this layer."),
		FNewMenuDelegate::CreateLambda([this, bIsBaseLayer](FMenuBuilder& SubMenuBuilder)
		{
			const TSharedRef<SWidget> StructViewer = CreateProviderStructViewer(FUAFLayerContentProviderBase::StaticStruct(), /*bContentProvider=*/true, bIsBaseLayer);
			SubMenuBuilder.AddWidget(StructViewer, FText::GetEmpty(), /*bNoIndent=*/true);
		}));

	// The base layer does not have a blend provider
	if (!bIsBaseLayer)
	{
		MenuBuilder.AddSubMenu(
			LOCTEXT("BlendProviderTypeLabel", "Blend Type"),
			LOCTEXT("BlendProviderTypeTooltip", "Changes the blend provider type of this layer."),
			FNewMenuDelegate::CreateLambda([this, bIsBaseLayer](FMenuBuilder& SubMenuBuilder)
			{
				const TSharedRef<SWidget> StructViewer = CreateProviderStructViewer(FUAFLayerBlendProviderBase::StaticStruct(), /*bContentProvider=*/false, bIsBaseLayer);
				SubMenuBuilder.AddWidget(StructViewer, FText::GetEmpty(), /*bNoIndent=*/true);
			}));
	}

	MenuBuilder.EndSection();

	return MenuBuilder.MakeWidget();
}

TSharedRef<SWidget> SLayerStack::CreateProviderStructViewer(const UScriptStruct* BaseStruct, bool bContentProvider, bool bIsBaseLayer) const
{
	const TSharedRef<FLayerProviderStructFilter> Filter = MakeShared<FLayerProviderStructFilter>();
	Filter->BaseStruct = BaseStruct;
	Filter->bIsBaseLayer = bIsBaseLayer;

	FStructViewerInitializationOptions Options;
	Options.Mode = EStructViewerMode::StructPicker;
	Options.DisplayMode = EStructViewerDisplayMode::ListView;
	Options.NameTypeToDisplay = EStructViewerNameTypeToDisplay::DisplayName;
	Options.StructFilter = Filter;
	Options.bShowNoneOption = false;
	Options.bAllowViewOptions = false;

	const FOnStructPicked OnPicked = FOnStructPicked::CreateSP(this, &SLayerStack::OnProviderStructPicked, bContentProvider);
	
	return SNew(SBox)
		.WidthOverride(280.0f)
		.MaxDesiredHeight(400.0f)
		[
			FModuleManager::LoadModuleChecked<FStructViewerModule>("StructViewer").CreateStructViewer(Options, OnPicked)
		];
}

void SLayerStack::OnProviderStructPicked(const UScriptStruct* PickedStruct, bool bContentProvider) const
{
	UUAFLayer* SelectedLayer = GetSelectedLayer();
	UUAFLayerStack_EditorData* EditorData = GetEditorData();
	if (PickedStruct && SelectedLayer && EditorData)
	{
		if (bContentProvider)
		{
			EditorData->SetLayerContentProviderType(SelectedLayer, PickedStruct);
		}
		else
		{
			EditorData->SetLayerBlendProviderType(SelectedLayer, PickedStruct);
		}
	}

	FSlateApplication::Get().DismissAllMenus();
}

void SLayerStack::OnLayerLayoutChanged()
{
	// Dismiss any open transient menus that may be parented under the row widgets we are about to regenerate.
	// Closing them now, while the rows are still valid, avoids any potential touching of freed state during a deferred teardown.
	FSlateApplication::Get().DismissAllMenus();
	
	CacheLayersForList();
	LayerListView->RebuildList();
}

void SLayerStack::OnLayerSelectionChanged(const TWeakObjectPtr<UUAFLayer> SelectedLayer) const
{
	if (const TSharedPtr<FLayerStackListItem> SelectedItem = FindListItemForLayer(SelectedLayer.Get()))
	{
		LayerListView->SetSelection(SelectedItem);
	}
	else
	{
		LayerListView->ClearSelection();
	}
}


void SLayerStack::SelectLayer(UUAFLayer* InLayer) const
{
	if (LayerListView.IsValid() && InLayer != nullptr)
	{
		if (const TSharedPtr<FLayerStackListItem> NewItem = FindListItemForLayer(InLayer))
		{
			// Mouse-click signalling is what syncs the details panel.
			LayerListView->SetSelection(NewItem, ESelectInfo::OnMouseClick);
		}
	}
}

void SLayerStack::OnNewLayerAdded(const TWeakObjectPtr<UUAFLayer> NewLayer) const
{
	const TSharedPtr<FLayerStackListItem> NewItem = FindListItemForLayer(NewLayer.Get());
	if (!NewItem.IsValid())
	{
		return;
	}

	LayerListView->SetSelection(NewItem);

	// Target the row after the new layer so the drop zone below it scrolls into view too
	const int32 NewItemIndex = CachedListItems.Find(NewItem);
	const int32 ScrollTargetIndex = FMath::Min(NewItemIndex + 1, CachedListItems.Num() - 1);
	LayerListView->RequestScrollIntoView(CachedListItems[ScrollTargetIndex]);
}

void SLayerStack::CacheLayersForList()
{
	UUAFLayerStack_EditorData* EditorData = GetEditorData();
	if (!EditorData)
	{
		CachedListItems.Empty();
		return;
	}

	const TArray<TObjectPtr<UUAFLayer>> Layers = EditorData->GetAllLayers();
	TArray<TSharedPtr<FLayerStackListItem>> NewListItems;
	NewListItems.Reserve(Layers.Num() + 1);
	for (const TObjectPtr<UUAFLayer>& Layer : Layers)
	{
		// Reuse existing items so the list view keeps the selection across layout changes
		TSharedPtr<FLayerStackListItem> Item = FindListItemForLayer(Layer);
		if (!Item.IsValid())
		{
			Item = MakeShared<FLayerStackLayerItem>(Layer);
		}
		NewListItems.Add(Item);
	}

	if (!AssetDropZoneItem.IsValid())
	{
		AssetDropZoneItem = MakeShared<FLayerStackAssetDropZoneItem>();
	}
	NewListItems.Add(AssetDropZoneItem);

	CachedListItems = MoveTemp(NewListItems);
}

UUAFLayer* SLayerStack::GetSelectedLayer() const
{
	if (LayerListView.IsValid())
	{
		const TArray<TSharedPtr<FLayerStackListItem>> SelectedItems = LayerListView->GetSelectedItems();
		if (SelectedItems.Num() > 0 && SelectedItems[0].IsValid())
		{
			return SelectedItems[0]->GetLayer();
		}
	}
	return nullptr;
}

TSharedPtr<FLayerStackListItem> SLayerStack::FindListItemForLayer(const UUAFLayer* InLayer) const
{
	if (InLayer)
	{
		for (const TSharedPtr<FLayerStackListItem>& Item : CachedListItems)
		{
			if (Item->GetLayer() == InLayer)
			{
				return Item;
			}
		}
	}
	return nullptr;
}

TSharedRef<SWidget> SLayerStack::CreateAddLayerButton(UUAFLayerStack_EditorData* EditorData)
{
	return SNew(SBorder)
		.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.WhiteBackground")))
		.BorderBackgroundColor(FStyleColors::AccentGreen)
		[
			SNew(SButton)
			.ContentPadding(FMargin(20.0f, 5.0f))
			.ButtonStyle(FUAFLayeringStyle::Get(), "AddLayerButton")
			.ForegroundColor(FStyleColors::White)
			.ToolTipText(LOCTEXT("AddLayerTooltip", "Adds a new layer"))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			.OnReleased_Lambda([WeakEditorData = TWeakObjectPtr<UUAFLayerStack_EditorData>(EditorData)]()
				{
					if (UUAFLayerStack_EditorData* PinnedEditorData = WeakEditorData.Get())
					{
						PinnedEditorData->AddDefaultAssetBasedLayer(FAssetData());
					}
				})
			.Content()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.Padding(5.0f)
				.AutoWidth()
				[
					SNew(SImage)
					.Image(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.AddLayerIcon")))
				]
				+ SHorizontalBox::Slot()
				.Padding(5.0f)
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(LOCTEXT("AddLayerLabel", "Add Layer"))
				]
			]
		];
}

}
#undef LOCTEXT_NAMESPACE
	
