// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Param/ParamType.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Widgets/SCompoundWidget.h"

struct FAnimNextVariableReference;
class UScriptStruct;
class UUAFRigVMAsset;
class FDragDropOperation;
class FDragDropEvent;
class SWidget;

namespace UE::UAF::Editor
{

/**
 * Wraps arbitrary content in a drop target that accepts UAF variable/function outliner drags, shows the same
 * drag-over feedback the pickers use, and (for a struct variable whose whole type doesn't match) pops an internal
 * sub-property chooser. On a completed drop it raises OnBindingDropped with the resolved binding; the owner applies it.
 */
class SBindableValueDropTarget : public SCompoundWidget
{
public:
	// The resolved binding to apply; the owner performs the binding (and any enum-class sync it entails).
	DECLARE_DELEGATE_OneParam(FOnBindingDropped, const FUAFPropertyBinding& /*Binding*/);

	SLATE_BEGIN_ARGS(SBindableValueDropTarget) : _BindableStruct(nullptr) {}
		SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_ARGUMENT(FAnimNextParamType, TargetType)
		SLATE_ARGUMENT(const UScriptStruct*, BindableStruct)
		SLATE_ARGUMENT(TWeakObjectPtr<const UUAFRigVMAsset>, UsingAsset)
		SLATE_EVENT(FOnBindingDropped, OnBindingDropped)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	struct FDropSource
	{
		EUAFBindingSourceType SourceType;
		FUAFPropertyBinding Binding;
	};

	// Resolves InOperation to a drop source, or unset when the operation isn't a bindable variable/function drag.
	static TOptional<FDropSource> ResolveDragSource(const TSharedPtr<FDragDropOperation>& InOperation);

	// Whether InSource can bind to this target (including consideration for, recursive, struct properties in which case bOutNeedsSubProperty/OutSubPropertyStruct are set)
	bool IsSourceCompatible(const FDropSource& InSource, bool& bOutNeedsSubProperty, const UScriptStruct*& OutSubPropertyStruct) const;

	bool CanDrop(TSharedPtr<FDragDropOperation> InOperation) const;
	void HandleDragEnter(const FDragDropEvent& InEvent) const;
	FReply HandleDropped(const FGeometry& InGeometry, const FDragDropEvent& InEvent);	
	
	void ShowSubPropertyChooser(const UScriptStruct* InSubPropertyStruct, const FAnimNextVariableReference& InDroppedVariable, const FVector2D& InScreenPosition);
	
	static bool IsPropertyCompatibleWithTargetType(const FProperty* InProperty, const FAnimNextParamType& InTargetType);

	FAnimNextParamType TargetType;
	const UScriptStruct* BindableStruct = nullptr;
	TWeakObjectPtr<const UUAFRigVMAsset> UsingAsset;
	FOnBindingDropped OnBindingDropped;
};

}
