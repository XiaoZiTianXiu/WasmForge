// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SGraphNodeResizable.h"
#include "Widgets/SCanvas.h"

namespace UE::StateTree::Editor::GraphView
{
class SHierarchyGraph;
class UHierarchyGraphNode_State;

/**
 * Slate widget for a single state in the hierarchy graph. Draws the state as a nested, resizable box with a title bar
 * and a canvas of transition pins, and keeps the node's stored position/bounds in sync as it is moved.
 */
class SHierarchyGraphNode_State : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SHierarchyGraphNode_State) {}
	SLATE_END_ARGS()

	/** Builds the widget for the given hierarchy graph node and sets its initial position from the node's stored data. */
	void Construct(const FArguments& InArgs, TNotNull<UHierarchyGraphNode_State*> InNode);

	/** Returns the desired size from the node's stored NodeWidth/NodeHeight. */
	virtual FVector2D ComputeDesiredSize(float) const override;

	/** Moves the widget, writes the new position back to the node data, and notifies the graph to recalculate bounds. */
	virtual void MoveTo(const FVector2f& NewPosition, FNodeSet& NodeFilter, bool bMarkDirty = true) override;

	/** Rebuilds the node's slate hierarchy: title bar, body, and the transition pin canvas. */
	virtual void UpdateGraphNode() override;

	/** Only the transition pins are given widgets; the Link pins are intentionally not displayed. */
	virtual void CreatePinWidgets() override;

	/** Moves the transition pin matching the given ID and direction to a new node-local position by setting its canvas slot directly. */
	void SetTransitionPinPosition(const FGuid& TransitionID, EEdGraphPinDirection Direction, FIntPoint Location);

	/** Returns the draw sort order, deeper states sort above their ancestors so nested nodes render on top. */
	int32 GetSortDepth() const;

	/** Returns the state's display name shown in the title bar. */
	FText GetTitle() const;

	/** Returns the state's description shown as the node tooltip. */
	FText GetNodeTooltip() const;

	/** Returns the state's title bar color, or a default if the state cannot be resolved. */
	FSlateColor GetStateColor() const;

private:
	/** The graph panel that owns this node widget. */
	TWeakPtr<SHierarchyGraph> GraphPanel;

	/** Canvas holding the transition pin widgets, positioned at their node-local edge locations. */
	TSharedPtr<SCanvas> PinCanvas;

	/** Canvas slot for each transition pin, keyed by transition ID and direction, so locations can be pushed straight to the slot. */
	TMap<TPair<FGuid, EEdGraphPinDirection>, SCanvas::FSlot*> TransitionPinSlots;
};

} //namespace UE::StateTree::Editor::GraphView
