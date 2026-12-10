// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleManager.h"
#include "IWorkspaceEditorModule.h"
#include "StructViewerFilter.h"
#include "UAFLayerStack_EditorData.h"
#include "Widgets/Views/SListView.h"

class UUAFLayer;
class FUICommandList;
class UUAFLayerStack;

#define UE_API UAFLAYERINGUNCOOKEDONLY_API

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Layering
{
	
// Struct-viewer filter for layer providers
class FLayerProviderStructFilter : public IStructViewerFilter
{
public:
	const UScriptStruct* BaseStruct = nullptr;
	
	bool bIsBaseLayer = false;

	virtual bool IsStructAllowed(const FStructViewerInitializationOptions&, const UScriptStruct* InStruct, TSharedRef<FStructViewerFilterFuncs>) override;

	virtual bool IsUnloadedStructAllowed(const FStructViewerInitializationOptions&, const FSoftObjectPath&, TSharedRef<FStructViewerFilterFuncs>) override
	{
		return false;
	}
};

class FLayerStackListItem;

class SLayerStack : public SCompoundWidget
{
	SLATE_DECLARE_WIDGET_API(SLayerStack, SCompoundWidget, UE_API)

public:
	SLATE_BEGIN_ARGS(SLayerStack) {}
		SLATE_ARGUMENT(UUAFLayerStack*, LayerStack)
		SLATE_ARGUMENT(TSharedPtr<UE::Workspace::IWorkspaceEditor>, WorkspaceEditor)
		SLATE_EVENT(FSimpleDelegate, OnSelectedLayerChanged)
	SLATE_END_ARGS()
	
	UE_API void Construct(const FArguments& InArgs);
	UE_API virtual ~SLayerStack() override;
	UE_API virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	UE_API void SelectLayer(UUAFLayer* InLayer) const;
	
	void RefreshListView() const;

	// If the given layer is currently selected in the list view
	bool IsLayerSelected(const UUAFLayer* InLayer) const;

private:
	// Returns the editor data of the displayed layer stack, if valid
	UUAFLayerStack_EditorData* GetEditorData() const;

	// Returns the layer of the currently selected list item, if any
	UUAFLayer* GetSelectedLayer() const;

	// Returns the list item representing the given layer, if any
	TSharedPtr<FLayerStackListItem> FindListItemForLayer(const UUAFLayer* InLayer) const;

	bool IsListScrollbarNeeded() const;

	TSharedRef<ITableRow> GenerateListRow(TSharedPtr<FLayerStackListItem> Item, const TSharedRef<STableViewBase>& OwnerTable) const;
	void OnListSelectionChanged(TSharedPtr<FLayerStackListItem> SelectedItem, ESelectInfo::Type SelectInfo) const;
	TSharedPtr<SWidget> OnConstructContextMenu() const;
	void OnLayerLayoutChanged();
	void OnLayerSelectionChanged(const TWeakObjectPtr<UUAFLayer> SelectedLayer) const;
	void OnNewLayerAdded(const TWeakObjectPtr<UUAFLayer> NewLayer) const;
	void CacheLayersForList();

	// Builds a struct viewer widget for picking a layer provider type.
	TSharedRef<SWidget> CreateProviderStructViewer(const UScriptStruct* BaseStruct, bool bContentProvider, bool bIsBaseLayer) const;
	
	// Applies a picked provider struct to the currently selected layer
	void OnProviderStructPicked(const UScriptStruct* PickedStruct, bool bContentProvider) const;
	
	// Builds the add layer button. Used both by the asset drop zone row and at the bottom of the stack while the list is scrolling.
	static TSharedRef<SWidget> CreateAddLayerButton(UUAFLayerStack_EditorData* EditorData);

private:
	TSharedPtr<SListView<TSharedPtr<FLayerStackListItem>>> LayerListView = nullptr;
	TArray<TSharedPtr<FLayerStackListItem>> CachedListItems;
	TSharedPtr<FLayerStackListItem> AssetDropZoneItem;

	TSharedPtr<FUICommandList> CommandList = nullptr;
	TWeakObjectPtr<UUAFLayerStack> LayerStack = nullptr;
	TWeakPtr<UE::Workspace::IWorkspaceEditor> WeakWorkspaceEditor = nullptr;
	
	friend class FLayerStackLayerItem;
	friend class FLayerStackAssetDropZoneItem;
};

}

#undef UE_API
