// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetData.h"
#include "ContentBrowserDelegates.h"
#include "Fonts/SlateFontInfo.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/SCompoundWidget.h"

class FAssetThumbnail;
class FAssetThumbnailPool;
class FDragDropOperation;
class FMenuBuilder;
class IAssetReferenceFilter;
class IPropertyHandle;
class SBorder;
class UScriptStruct;
enum class ECheckBoxState : uint8;
struct FSlateBrush;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::AnimNodeEditor
{
	/** The descriptor an SUAFAnimNodeDescSelector is currently showing. */
	struct FUAFAnimNodeDescSelection
	{
		/** The descriptor's type; null when nothing is set, or when several are being edited and their types differ. */
		const UScriptStruct* Struct = nullptr;

		/** The asset the descriptor carries; invalid when it has none, or when several descriptors carry different ones. */
		FAssetData Asset;

		/** False when several descriptors are being edited and they don't all agree, which the selector reads out as "Multiple Values". */
		bool bUniform = true;
	};

	/**
	 * Selector for a single anim node descriptor: a thumbnail of the asset the descriptor carries, next to a dropdown
	 * that swaps it for another.
	 *
	 * The dropdown holds a content browser asset picker over every asset with a registered FUAFAnimNodeDataFactory, a
	 * row of quick filters that narrow it to one asset type, and - where the owner supplies OnSetStruct - a submenu of
	 * the descriptor types that aren't backed by an asset at all. It opens narrowed to the type of asset the descriptor
	 * already carries, which is what the user is usually after, and toggling that filter off reaches the rest.
	 *
	 * The widget keeps no state about the descriptor itself: everything it shows comes from OnGetSelection and every
	 * edit goes back out through OnSetAsset, OnSetStruct and OnClear, so it works the same over a property handle in a
	 * details panel and over a node in a graph.
	 */
	class SUAFAnimNodeDescSelector : public SCompoundWidget
	{
	public:
		/** The descriptor to show. Polled rather than pushed, so the selector always reflects the current state. */
		DECLARE_DELEGATE_RetVal(FUAFAnimNodeDescSelection, FOnGetSelection);

		/** Replace the descriptor with one built from Asset by its registered factory. */
		DECLARE_DELEGATE_OneParam(FOnSetAsset, UObject* /*Asset*/);

		/** Replace the descriptor with a default one of the given type. */
		DECLARE_DELEGATE_OneParam(FOnSetStruct, const UScriptStruct* /*Struct*/);

		/** The descriptor types the owner allows; the selector offers the ones with no asset under "Other Nodes". */
		DECLARE_DELEGATE_RetVal(TArray<const UScriptStruct*>, FOnGetNodeTypes);

		SLATE_BEGIN_ARGS(SUAFAnimNodeDescSelector)
			: _ThumbnailSize(46)
			, _MenuWidth(300.0f)
			, _AllowAssetContextMenu(true)
			, _ShowOtherNodesMenu(true)
			, _AllowModifiers(true)
		{}
			SLATE_EVENT(FOnGetSelection, OnGetSelection)

			SLATE_EVENT(FOnSetAsset, OnSetAsset)

			/** Left unbound, the "Other Nodes" submenu is left out and only assets can be picked. */
			SLATE_EVENT(FOnSetStruct, OnSetStruct)

			SLATE_EVENT(FOnGetNodeTypes, OnGetNodeTypes)

			/** Left unbound, the "Clear" entry is left out, for owners an empty descriptor means nothing to. */
			SLATE_EVENT(FSimpleDelegate, OnClear)

			/** Keeps the picker from offering assets the owning asset isn't allowed to reference. */
			SLATE_ARGUMENT(TSharedPtr<IAssetReferenceFilter>, AssetReferenceFilter)

			SLATE_ARGUMENT(TSharedPtr<FAssetThumbnailPool>, ThumbnailPool)

			/** Handed to the asset picker, which reads the property's own metadata off it. */
			SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, PropertyHandle)

			/** Opens the asset as a document in this workspace where it can be, rather than in its own editor. */
			SLATE_ARGUMENT(TWeakPtr<UE::Workspace::IWorkspaceEditor>, WorkspaceEditor)

			/** Font for the selector button's label. Defaults to the details panel's regular font. */
			SLATE_ARGUMENT(FSlateFontInfo, Font)

			SLATE_ARGUMENT(int32, ThumbnailSize)

			SLATE_ARGUMENT(float, MenuWidth)

			/** Right click offering asset Copy/Paste. Off where the owner has a context menu of its own, as a graph node has. */
			SLATE_ARGUMENT(bool, AllowAssetContextMenu)

			/**
			 * The "Other Nodes" submenu of the node types that take no asset. Off where the node's type is the owner's
			 * to choose rather than the selector's, which also makes the selector read as the asset picker it then is.
			 */
			SLATE_ARGUMENT(bool, ShowOtherNodesMenu)

			/**
			 * Off for a slot that gives the node it holds no input pose, such as a FUAFAnimNodeDescEx base. The
			 * selector then offers no asset that makes a modifier, because a modifier there would wrap nothing.
			 */
			SLATE_ARGUMENT(bool, AllowModifiers)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs);

		// SWidget interface
		virtual void Tick(const FGeometry& AllottedGeometry, const double CurrentTime, const float DeltaTime) override;

	private:
		/** What the owner currently has selected, or an empty selection when nothing is bound. */
		FUAFAnimNodeDescSelection GetSelection() const;

		/** Whether an asset can replace the current descriptor, by the same rules for the picker, a drop and a paste. */
		bool CanAssignAsset(const FAssetData& AssetData) const;

		/** Drag and drop handling for assets with a registered Anim Node Desc factory. */
		bool OnAllowAssetDrop(TSharedPtr<FDragDropOperation> DragDropOperation) const;
		FReply OnAssetDropped(const FGeometry& Geometry, const FDragDropEvent& DragDropEvent);

		// Selector dropdown: an asset picker, plus an "Other Nodes" submenu of the asset-less node types
		TSharedRef<SWidget> MakeSelectorMenu();
		void BuildOtherNodesSubMenu(FMenuBuilder& MenuBuilder);
		TSharedRef<SWidget> MakeAssetPickerWidget();
		void OnNodeTypePicked(const UScriptStruct* InStruct);
		void OnClear();

		// Asset-type quick-filter buttons shown above the asset picker
		TSharedRef<SWidget> MakeAssetTypeFilterBar();
		void OnAssetTypeFilterToggled(const UClass* AssetClass, ECheckBoxState NewState);
		void OnRecentFilterToggled(ECheckBoxState NewState);
		void ApplyAssetTypeFilter();

		/** The type the quick filters start on: the type of asset the descriptor carries, or the one it is declared to take. */
		const UClass* GetDefaultAssetTypeFilterClass() const;

		/** Package names of the editor's recently-opened assets, backing the "Recent" quick filter. */
		TArray<FName> GetRecentAssetPackageNames() const;

		// Asset Copy/Paste support (right click on the selector, and the dropdown's Current Asset section)
		bool CanCopyAsset() const;
		void OnCopyAsset() const;
		bool CanPasteAsset() const;
		void OnPasteAsset();
		TSharedRef<SWidget> MakeAssetContextMenu();

		// Asset selection from the embedded content-browser picker
		void OnAssetPicked(const FAssetData& AssetData);
		void OnAssetEnterPressed(const TArray<FAssetData>& SelectedAssets);

		/** Index 0 shows the asset thumbnail, index 1 the node type's struct icon. */
		int32 GetThumbnailWidgetIndex() const;
		const FSlateBrush* GetStructIcon() const;
		const FSlateBrush* GetThumbnailBorder() const;
		FReply OnThumbnailDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent);

		/** Opens the selected asset, as a document in the hosting workspace where it takes one, or in its own editor. */
		void OpenSelectedAsset();

		// Content-browser action buttons (Use Selected / Browse To)
		bool IsAssetSelected() const;
		bool IsNonAssetNodeSelected() const;
		bool CanUseSelectedAsset() const;
		void OnUseSelectedAsset();

		/** Browses to the asset, or opens it while alt is held. */
		void OnBrowseToAsset();
		const FSlateBrush* GetBrowseIcon() const;
		FText GetBrowseToolTip() const;

		/** Selector button label: the asset's name, the type's name, or a placeholder. */
		FText GetButtonText() const;

		FOnGetSelection OnGetSelectionDelegate;
		FOnSetAsset OnSetAssetDelegate;
		FOnSetStruct OnSetStructDelegate;
		FOnGetNodeTypes OnGetNodeTypesDelegate;
		FSimpleDelegate OnClearDelegate;

		/** Filters selectable and droppable assets to those the owning asset may legally reference. */
		TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter;

		TSharedPtr<FAssetThumbnailPool> ThumbnailPool;

		TSharedPtr<IPropertyHandle> PropertyHandle;

		/** The workspace editor hosting the selector, if any. */
		TWeakPtr<UE::Workspace::IWorkspaceEditor> WeakWorkspaceEditor;

		/** Thumbnail for the currently selected asset, refreshed from Tick when the descriptor changes underneath us. */
		TSharedPtr<FAssetThumbnail> Thumbnail;

		/** What Thumbnail was last set to, so Tick only touches it when the asset has actually changed. */
		FSoftObjectPath ThumbnailAssetPath;

		/** The thumbnail's inner border; its hover state drives the rounded border overlay brush. */
		TSharedPtr<SBorder> ThumbnailBorder;

		/** Bound by the asset picker so the quick-filter buttons can replace its class filter at runtime. */
		FSetARFilterDelegate SetAssetFilter;

		/** Asset class the quick-filter buttons are currently narrowed to (null = show all valid node assets). */
		TWeakObjectPtr<const UClass> ActiveAssetTypeFilter;

		/** True while the "Recent" quick filter is active (mutually exclusive with the asset-type buttons). */
		bool bRecentFilterActive = false;

		/** Whether the dropdown offers the asset-less node types, and so whether the selector selects nodes or assets. */
		bool bShowOtherNodesMenu = true;

		/** Whether the slot accepts a modifier, handed to the descriptor factory when it filters the assets. */
		bool bAllowModifiers = true;

		int32 ThumbnailSize = 46;
		float MenuWidth = 300.0f;
	};
}
