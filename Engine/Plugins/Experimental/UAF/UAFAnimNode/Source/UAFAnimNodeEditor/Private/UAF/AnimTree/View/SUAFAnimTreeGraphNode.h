// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphNode.h"
#include "UAF/AnimNodeCore/SUAFAnimNodeDescSelector.h"

class IAssetReferenceFilter;
class IDetailTreeNode;
class IPropertyRowGenerator;
class SBox;
class SGridPanel;
class UUAFAnimTreeEdGraphNode;

namespace UE::UAF::AnimNodeEditor
{
	/**
	 * An anim tree node.
	 *
	 * Adds two things to the default node. On descriptors built around an asset, an inline asset selector showing the
	 * asset's thumbnail; picking a different asset type swaps the node's descriptor for that type's. On every node, an
	 * inline editor for the descriptor's properties, which the user can expand to reach the ones that are not tagged to
	 */
	class SUAFAnimTreeGraphNode : public SGraphNode
	{
	public:
		SLATE_BEGIN_ARGS(SUAFAnimTreeGraphNode) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, UUAFAnimTreeEdGraphNode* InNode);

	protected:
		// SGraphNode interface
		virtual TSharedRef<SWidget> CreateNodeContentArea() override;
		virtual void CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox) override;
		virtual FSlateColor GetNodeTitleColor() const override;

	private:
		/** The pin row, with the asset selector in it on nodes that have one. */
		TSharedRef<SWidget> CreatePinRow();

		/** The asset selector, sat between the input pins and the output pose pin. */
		TSharedRef<SWidget> CreateAssetSelector();

		/** Collapsed while the descriptor asks for its asset selector to be hidden, e.g. when its asset input is bound. */
		EVisibility GetAssetSelectorVisibility() const;

		/** The chevron that toggles between the properties tagged to show on the node and all of them. */
		TSharedRef<SWidget> CreateExpansionToggle();

		UUAFAnimTreeEdGraphNode* GetAnimTreeNode() const;

		/** The descriptor the node currently carries, which is what the selector displays. */
		FUAFAnimNodeDescSelection GetSelectorSelection() const;

		/** Swaps the node's descriptor for the one the asset's factory builds. */
		void OnAssetSelected(UObject* Asset);

		/** Creates the row generator if this node doesn't have one yet. */
		void EnsurePropertyRowGenerator();

		/** Rebuilds the property rows from the generator's current tree. Cheap enough to run on any change. */
		void RefreshInlineProperties();

		// Adds a property row to the grid, then its children when it is expanded.
		// Rows with children (structs, property bags) get an expander, as they do in a details panel, since their own value widget shows nothing of what is inside.
		void AddPropertyRow(const TSharedRef<IDetailTreeNode>& InRow, const FString& InParentKey, int32 InDepth, SGridPanel& InGrid, int32& InOutGridRow);

		// Whether a row with children shows them.
		// A row the user hasn't toggled shows them when bInExpandedByDefault is true.
		bool IsRowExpanded(const FString& InRowKey, bool bInExpandedByDefault) const;
		void ToggleRowExpanded(const FString& InRowKey, bool bInExpandedByDefault);

		/** Hidden on descriptors whose every property is already on the node face, since there is nothing to reveal. */
		EVisibility GetExpansionToggleVisibility() const;

		ECheckBoxState IsExpandedChecked() const;
		void OnExpandedChanged(ECheckBoxState NewState);
		const FSlateBrush* GetExpansionToggleImage() const;

		/** Keeps the picker from offering assets this tree isn't allowed to reference. */
		TSharedPtr<IAssetReferenceFilter> AssetReferenceFilter;

		/** Supplies the name and value widgets for the descriptor's properties without a details view around them. */
		TSharedPtr<IPropertyRowGenerator> PropertyRowGenerator;

		/** Holds the property rows, so a refresh doesn't have to rebuild the whole node. */
		TSharedPtr<SBox> PropertyRowContainer;

		/** Whether the descriptor has a property that only expanding reveals, which is what the toggle is for. */
		bool bHasExpandableProperties = false;

		// Rows the user expanded or collapsed away from their default, keyed by their path in the row tree.
		// The overrides are not saved.
		TMap<FString, bool> RowExpansionOverrides;
	};
}
