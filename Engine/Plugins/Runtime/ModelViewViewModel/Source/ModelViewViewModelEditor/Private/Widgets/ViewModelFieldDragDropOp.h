// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Field.h"
#include "DragAndDrop/DecoratedDragDropOp.h"
#include "Misc/Guid.h"

class FScopedTransaction;
class UWidgetBlueprint;

namespace UE::MVVM
{

class FViewModelFieldDragDropOp : public FDecoratedDragDropOp
{
public:
	DRAG_DROP_OPERATOR_TYPE(FViewModelFieldDragDropOp, FDecoratedDragDropOp)

	FViewModelFieldDragDropOp();
	virtual void OnDrop(bool bDropWasHandled, const FPointerEvent& MouseEvent) override;
	static TSharedRef<FViewModelFieldDragDropOp> New(TArray<FFieldVariant> InField, const FGuid& ViewModelId, UWidgetBlueprint* InWidgetBP);

	TArray<FFieldVariant> DraggedField;
	FGuid ViewModelId;
	TWeakObjectPtr<UWidgetBlueprint> WidgetBP;
	TUniquePtr<FScopedTransaction> Transaction;
};

} // namespace