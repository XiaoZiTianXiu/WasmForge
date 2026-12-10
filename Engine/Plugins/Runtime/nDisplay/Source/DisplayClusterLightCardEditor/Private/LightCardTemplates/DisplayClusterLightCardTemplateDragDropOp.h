// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DragAndDrop.h"
#include "DragAndDrop/DecoratedDragDropOp.h"

class UDisplayClusterLightCardTemplate;

class FDisplayClusterLightCardTemplateDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FDisplayClusterLightCardTemplateDragDropOp, FDecoratedDragDropOp)

	FDisplayClusterLightCardTemplateDragDropOp() :
		bCanBeDropped(true)
	{ }

	static TSharedRef<FDisplayClusterLightCardTemplateDragDropOp> New(TWeakObjectPtr<UDisplayClusterLightCardTemplate> InTemplate);

	TWeakObjectPtr<UDisplayClusterLightCardTemplate> GetTemplate() const { return LightCardTemplate; }
	
	// Begin FDragDropOperation
protected:
	virtual void Construct() override;
	// End FDragDropOperation

public:
	void SetDropAsInvalid(FText Message = FText::GetEmpty());
	void SetDropAsValid(FText Message = FText::GetEmpty());
	bool CanBeDropped() const { return bCanBeDropped; }

protected:
	virtual FText GetHoverText() const { return FText::GetEmpty(); }

protected:
	bool bCanBeDropped;

private:
	TWeakObjectPtr<UDisplayClusterLightCardTemplate> LightCardTemplate;
};