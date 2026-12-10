// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISceneOutlinerTreeItem.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class IPropertyHandle;

struct FObjectMixerEditorListRowData;

class SInlinePropertyCellWidget : public SCompoundWidget
{
public:
	
	SLATE_BEGIN_ARGS(SInlinePropertyCellWidget)
	{}

	SLATE_EVENT(TDelegate<void(const FPropertyChangedEvent&)>, OnPropertyValueChanged)

	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs, const FName InColumnName, const TSharedRef<ISceneOutlinerTreeItem> RowPtr);

	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	FReply MakePropertyContextMenu(const FPointerEvent& MouseEvent);

protected:

	void CopyPropertyValue() const;

	void PastePropertyValue() const;

	bool CanPaste() const;

	void CopyPropertyName() const;

	TWeakPtr<ISceneOutlinerTreeItem> WeakRowPtr;
	FName ColumnName;
};
