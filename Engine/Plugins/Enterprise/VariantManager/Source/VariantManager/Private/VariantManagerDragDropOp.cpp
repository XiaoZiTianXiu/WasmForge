// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariantManagerDragDropOp.h"


#define LOCTEXT_NAMESPACE "VariantManagerDragDropOp"


TSharedRef<FVariantManagerDragDropOp> FVariantManagerDragDropOp::New(TArray<TSharedRef<FVariantManagerDisplayNode>>& InDraggedNodes)
{
	TSharedRef<FVariantManagerDragDropOp> NewOp = MakeShareable(new FVariantManagerDragDropOp);

	NewOp->DraggedNodes = InDraggedNodes;
	NewOp->Construct();

	return NewOp;
}

TArray<TSharedRef<FVariantManagerDisplayNode>>& FVariantManagerDragDropOp::GetDraggedNodes()
{
	return DraggedNodes;
}

#undef LOCTEXT_NAMESPACE
