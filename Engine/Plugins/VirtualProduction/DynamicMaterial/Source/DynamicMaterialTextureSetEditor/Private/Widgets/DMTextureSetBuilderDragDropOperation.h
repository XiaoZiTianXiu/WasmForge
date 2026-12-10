// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DragAndDrop/AssetDragDropOp.h"

class FDMTextureSetBuilderDragDropOperation : public FAssetDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FDMTextureSetBuilderDragDropOperation, FAssetDragDropOp)

	static TSharedRef<FDMTextureSetBuilderDragDropOperation> New(const FAssetData& InAssetData, int32 InIndex, bool bInIsMaterialProperty);

	virtual ~FDMTextureSetBuilderDragDropOperation() override = default;

	int32 GetIndex() const;

	bool IsMaterialProperty() const;

	//~ Begin FDragDropOperation
	virtual FCursorReply OnCursorQuery();
	//~ End FDragDropOperation

protected:
	int32 Index = -1;
	bool bIsMaterialProperty = false;
};
