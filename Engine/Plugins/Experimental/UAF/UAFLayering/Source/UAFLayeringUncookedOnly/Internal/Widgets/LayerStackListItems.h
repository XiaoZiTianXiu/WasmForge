// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class ITableRow;
class STableViewBase;
class UUAFLayer;

namespace UE::UAF::Layering
{

class SLayerStack;

// Entry in the layer stack list view. Each kind of row derives from this and generates its own row widget.
class FLayerStackListItem
{
public:
	virtual ~FLayerStackListItem() = default;

	// Generates the list view row for this item
	virtual TSharedRef<ITableRow> GenerateRow(const TSharedRef<STableViewBase>& OwnerTable, const TSharedRef<const SLayerStack>& LayerStackWidget) const = 0;

	// If this item should be selectable or navigable in the list view
	virtual bool IsSelectableOrNavigable() const { return false; }

	// Get the layer if this item represents one. Returns nullptr for non-layer items or if the layer is no longer valid.
	virtual UUAFLayer* GetLayer() const { return nullptr; }
};

// Row for a single layer.
class FLayerStackLayerItem final : public FLayerStackListItem
{
public:
	explicit FLayerStackLayerItem(UUAFLayer* InLayer);

	virtual TSharedRef<ITableRow> GenerateRow(const TSharedRef<STableViewBase>& OwnerTable, const TSharedRef<const SLayerStack>& LayerStackWidget) const override;
	virtual bool IsSelectableOrNavigable() const override;
	virtual UUAFLayer* GetLayer() const override;

private:
	TWeakObjectPtr<UUAFLayer> Layer;
};

// Asset drop down zone list item, so it can scroll with the layers.
class FLayerStackAssetDropZoneItem final : public FLayerStackListItem
{
public:
	virtual TSharedRef<ITableRow> GenerateRow(const TSharedRef<STableViewBase>& OwnerTable, const TSharedRef<const SLayerStack>& LayerStackWidget) const override;
};

}
