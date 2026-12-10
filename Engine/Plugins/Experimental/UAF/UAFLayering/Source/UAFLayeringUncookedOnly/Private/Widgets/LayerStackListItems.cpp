// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/LayerStackListItems.h"

#include "AnimNextAnimGraphSettings.h"
#include "LayerDragDropOp.h"
#include "Layers/UAFLayerAssetProvider.h"
#include "SAssetDropTarget.h"
#include "UAFLayerStack_EditorData.h"
#include "UAFLayeringStyle.h"
#include "Layers/UAFBaseLayer.h"
#include "Layers/UAFLayer.h"
#include "Styling/StyleColors.h"
#include "Widgets/SLayerStack.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "LayerStackListItems"

namespace UE::UAF::Layering
{

FLayerStackLayerItem::FLayerStackLayerItem(UUAFLayer* InLayer)
	: Layer(InLayer)
{
}

TSharedRef<ITableRow> FLayerStackLayerItem::GenerateRow(const TSharedRef<STableViewBase>& OwnerTable, const TSharedRef<const SLayerStack>& LayerStackWidget) const
{
	const TWeakObjectPtr<UUAFLayerStack_EditorData> WeakEditorData = LayerStackWidget->GetEditorData();

	return SNew(STableRow<TSharedPtr<FLayerStackListItem>>, OwnerTable)
		.Padding(3.0f)
		.Style(FUAFLayeringStyle::Get(), "LayerStack.ListViewRow")
		.ShowWires(true)
		.ShowSelection(true)
		.OnDragDetected_Lambda([WeakLayer = Layer](const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
			{
				if (MouseEvent.IsMouseButtonDown(EKeys::LeftMouseButton))
				{
					// Check if this is a base layer, we won't allow drag and drop operations on these
					UUAFLayer* DraggedLayer = WeakLayer.Get();
					if (DraggedLayer && !DraggedLayer->IsA<UUAFBaseLayer>())
					{
						const TSharedRef<FLayerDragDropOp> DragDropOp = FLayerDragDropOp::New(DraggedLayer);
						return FReply::Handled().BeginDragDrop(DragDropOp);
					}
				}

				return FReply::Unhandled();
			})
		.OnCanAcceptDrop_Lambda([](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FLayerStackListItem> TargetItem) -> TOptional<EItemDropZone>
			{
				TOptional<EItemDropZone> ReturnedDropZone = DropZone;
				const TSharedPtr<FLayerDragDropOp> LayerDragDropOp = DragDropEvent.GetOperationAs<FLayerDragDropOp>();
				if (LayerDragDropOp.IsValid())
				{
					// If the target is a base layer, we can only drop below it
					const UUAFLayer* TargetLayer = TargetItem->GetLayer();
					if (TargetLayer && TargetLayer->IsA<UUAFBaseLayer>())
					{
						ReturnedDropZone = EItemDropZone::BelowItem;
					}
				}

				return ReturnedDropZone;
			})
		.OnAcceptDrop_Lambda([WeakEditorData](const FDragDropEvent& DragDropEvent, EItemDropZone DropZone, TSharedPtr<FLayerStackListItem> TargetItem) -> FReply
			{
				const TSharedPtr<FLayerDragDropOp> LayerDragDropOp = DragDropEvent.GetOperationAs<FLayerDragDropOp>();
				UUAFLayerStack_EditorData* EditorData = WeakEditorData.Get();
				UUAFLayer* TargetLayer = TargetItem->GetLayer();
				if (LayerDragDropOp.IsValid() && EditorData && LayerDragDropOp->DraggedLayer.IsValid() && TargetLayer)
				{
					int32 TargetIndex = EditorData->GetIndexForLayer(TargetLayer, EBaseLayerInclusion::Exclude);
					if (DropZone == EItemDropZone::BelowItem)
					{
						TargetIndex += 1;
					}

					EditorData->MoveLayerToIndex(LayerDragDropOp->DraggedLayer.Get(), TargetIndex);

					return FReply::Handled();
				}
				return FReply::Unhandled();
			})
		[
			Layer.IsValid() ? Layer->CreateLayerWidget(LayerStackWidget) : SNullWidget::NullWidget
		];
}

bool FLayerStackLayerItem::IsSelectableOrNavigable() const
{
	return Layer.IsValid();
}

UUAFLayer* FLayerStackLayerItem::GetLayer() const
{
	return Layer.Get();
}

TSharedRef<ITableRow> FLayerStackAssetDropZoneItem::GenerateRow(const TSharedRef<STableViewBase>& OwnerTable, const TSharedRef<const SLayerStack>& LayerStackWidget) const
{
	const TWeakPtr<const SLayerStack> WeakLayerStackWidget = LayerStackWidget;
	const TWeakObjectPtr<UUAFLayerStack_EditorData> WeakEditorData = LayerStackWidget->GetEditorData();

	return SNew(STableRow<TSharedPtr<FLayerStackListItem>>, OwnerTable)
		.Style(&FUAFLayeringStyle::Get().GetWidgetStyle<FTableRowStyle>("LayerStack.AssetDropZoneRow"))
		.ShowSelection(false)
		.OnCanAcceptDrop_Lambda([](const FDragDropEvent& DragDropEvent, EItemDropZone, TSharedPtr<FLayerStackListItem>) -> TOptional<EItemDropZone>
			{
				// Dropping a layer onto the drop zone moves it to the end of the stack
				if (DragDropEvent.GetOperationAs<FLayerDragDropOp>().IsValid())
				{
					return EItemDropZone::AboveItem;
				}
				return TOptional<EItemDropZone>();
			})
		.OnAcceptDrop_Lambda([WeakEditorData](const FDragDropEvent& DragDropEvent, EItemDropZone, TSharedPtr<FLayerStackListItem>) -> FReply
			{
				const TSharedPtr<FLayerDragDropOp> LayerDragDropOp = DragDropEvent.GetOperationAs<FLayerDragDropOp>();
				UUAFLayerStack_EditorData* EditorData = WeakEditorData.Get();
				if (LayerDragDropOp.IsValid() && EditorData && LayerDragDropOp->DraggedLayer.IsValid())
				{
					const int32 LastLayerIndex = EditorData->GetNumLayers(EBaseLayerInclusion::Exclude) - 1;
					EditorData->MoveLayerToIndex(LayerDragDropOp->DraggedLayer.Get(), LastLayerIndex);
					return FReply::Handled();
				}
				return FReply::Unhandled();
			})
		[
			SNew(SBox)
			.MinDesiredHeight(50.0f)
			.Padding(20.0f)
			[
				SNew(SAssetDropTarget)
				.bSupportsMultiDrop(false)
				.OnAreAssetsAcceptableForDrop_Lambda([WeakEditorData](TArrayView<FAssetData> InAssets)
					{
						const TArray<UClass*> AllowedClasses = UAnimNextAnimGraphSettings::GetAllowedAssetClasses();
						for (const FAssetData& AssetData : InAssets)
						{
							// The same rule as the layer asset picker. The loaded asset is checked again when the layer is added
							if (AllowedClasses.Contains(AssetData.GetClass()) && FUAFLayerAssetProvider::CanUseAsLayerAsset(AssetData, WeakEditorData.Get()))
							{
								return true;
							}
						}
						return false;
					})
				.OnAssetsDropped_Lambda([WeakEditorData](const FDragDropEvent&, TArrayView<FAssetData> InAssets)
					{
						if (UUAFLayerStack_EditorData* EditorData = WeakEditorData.Get())
						{
							const TArray<UClass*> AllowedClasses = UAnimNextAnimGraphSettings::GetAllowedAssetClasses();
							for (const FAssetData& AssetData : InAssets)
							{
								if (AllowedClasses.Contains(AssetData.GetClass()) && FUAFLayerAssetProvider::CanUseAsLayerAsset(AssetData, EditorData))
								{
									EditorData->AddDefaultAssetBasedLayer(AssetData);
								}
							}
						}
					})
				[
					SNew(SBorder)
					.VAlign(VAlign_Fill)
					.HAlign(HAlign_Fill)
					.BorderImage(FUAFLayeringStyle::Get().GetBrush(TEXT("Layer.AddLayerBackground")))
					[
						SNew(SWidgetSwitcher)
						.WidgetIndex_Lambda([WeakLayerStackWidget]()
							{
								// While the list scrolls, SLayerStack shows an always-visible add layer button at the bottom instead
								const TSharedPtr<const SLayerStack> PinnedLayerStackWidget = WeakLayerStackWidget.Pin();
								return PinnedLayerStackWidget.IsValid() && PinnedLayerStackWidget->IsListScrollbarNeeded() ? 1 : 0;
							})
						+ SWidgetSwitcher::Slot()
						[
							SNew(SBox)
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.Padding(0.0f, 10.0f)
							[
								SLayerStack::CreateAddLayerButton(WeakEditorData.Get())
							]
						]
						+ SWidgetSwitcher::Slot()
						[
							SNew(SBox)
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							.Padding(0.0f, 20.0f)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("AssetDropZoneLabel", "Drop an animation asset here to add a layer"))
								.ColorAndOpacity(FStyleColors::Foreground)
							]
						]
					]
				]
			]
		];
}

}

#undef LOCTEXT_NAMESPACE
