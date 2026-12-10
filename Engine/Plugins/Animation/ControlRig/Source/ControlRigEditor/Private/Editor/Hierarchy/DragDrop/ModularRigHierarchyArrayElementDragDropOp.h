// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Input/DragAndDrop.h"
#include "UObject/NameTypes.h"

/** A drag/drop operation for reordering a single entry within a modular rig array connector's target list. */
class FModularRigHierarchyArrayElementDragDropOp 
	: public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FModularRigHierarchyArrayElementDragDropOp, FDragDropOperation)

	static TSharedRef<FModularRigHierarchyArrayElementDragDropOp> New(
		const FName& InModuleName, 
		const FString& InConnectorName, 
		const int32 InDragFromIndex);

	//~ Begin FDragDropOperation interface
	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override;
	//~ End FDragDropOperation interface

	/** Returns the module that owns the array connector being reordered */
	const FName& GetModuleName() const
	{
		return ModuleName;
	}

	/** Returns the connector whose target list is being reordered */
	const FString& GetConnectorName() const
	{
		return ConnectorName;
	}

	/** Returns the array index where this operation was initiated */
	int32 GetDragFromIndex() const
	{
		return DragFromIndex;
	}

private:
	/** The module owning the array connector */
	FName ModuleName;

	/** The array connector whose entry is being reordered */
	FString ConnectorName;

	/** The array index where this operation was initiated */
	int32 DragFromIndex = INDEX_NONE;
};
