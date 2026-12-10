// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class ICompositePassListOwner;
class SCompositePassTree;
class UCompositePassBase;
class UCompositeLayerBase;
class UCompositeLayerPlate;

/**
 * Identifies a pass by its position within its owning layer's pass list(s): the group index
 * (INDEX_NONE for single-list layers) and the index within that group. Unlike a raw pass pointer,
 * this stays meaningful across pass-panel rebuilds and across sibling layers, so it can be used to
 * persist a pass selection when the panel is torn down and recreated for a different layer.
 */
struct FCompositePassPosition
{
	int32 GroupIndex = INDEX_NONE;
	int32 PassIndex = INDEX_NONE;

	/** A position is valid once it references a real pass slot; the group may legitimately be INDEX_NONE. */
	bool IsValid() const { return PassIndex != INDEX_NONE; }
};

/**
 * A panel that displays a tree view and a details panel for passes within the plate composite layer
 */
class SCompositePassTreePanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCompositePassTreePanel) { }
		SLATE_EVENT(FSimpleDelegate, OnLayoutSizeChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedPtr<ICompositePassListOwner>& InPassListOwner);

	virtual ~SCompositePassTreePanel() override;

	// SWidget interface
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	// End of SWidget interface

	/** Selects the specified passes in the pass tree */
	void SelectPasses(TArray<UCompositePassBase*>& InPasses);

	/** Gets a list of currently selected passes in the pass tree */
	TArray<UCompositePassBase*> GetSelectedPasses() const;

	/** Gets the layer whose passes this panel displays, or nullptr if it is no longer valid. */
	UCompositeLayerBase* GetOwningLayer() const;

	/** Gets the position of the first selected pass, or an invalid position if nothing is selected. */
	FCompositePassPosition GetSelectedPassPosition() const;

	/** Selects the pass at the given position, if it resolves to a valid pass in the owner's list(s). */
	void SelectPassByPosition(const FCompositePassPosition& InPosition);

private:
	/** Raised when the selected items in the tree view have changed */
	void OnTreeViewSelectionChanged(const TArray<UObject*>& Objects);
	
private:
	/** The owner whose passes are being displayed; used to resolve pass-list adjacency for viewport gizmo parenting. */
	TSharedPtr<ICompositePassListOwner> PassListOwner;

	/** Tree view that displays a hierarchical list of passes in the plate */
	TSharedPtr<SCompositePassTree> TreeView;

	/** The details view to display selected pass properties */
	TSharedPtr<IDetailsView> DetailsView;

	/** To identify when the details view has changed size by showing a new object or expanding a property group, keep track of its reported row count every tick */
	int32 CachedDetailsViewRowCount = 0;

	/** Flag used to indicate if OnLayoutSizeChanged needs to be called on the next tick */
	bool bLayoutSizeChanged = false;
	
	/** Delegate that is raised when a potential size change has been detected in the panel (e.g. the details panel is displaying a new object) */
	FSimpleDelegate OnLayoutSizeChanged;
};
