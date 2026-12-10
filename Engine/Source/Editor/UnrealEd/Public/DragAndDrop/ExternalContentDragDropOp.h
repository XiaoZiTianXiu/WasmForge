// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Misc/Guid.h"

class FExternalContentDragDropOp : public FAssetDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FExternalContentDragDropOp, FAssetDragDropOp)

	FExternalContentDragDropOp() : Guid(FGuid::NewGuid()) {}
	virtual ~FExternalContentDragDropOp() = default;

	const FGuid& GetGuid() const { return Guid; }

private:
	FGuid Guid;
};
