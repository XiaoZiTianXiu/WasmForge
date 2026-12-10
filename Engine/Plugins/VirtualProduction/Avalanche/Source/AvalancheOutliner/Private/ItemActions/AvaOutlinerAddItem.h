// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerItemAction.h"
#include "Item/AvaOutlinerItemParameters.h"

/**
 * Item Action responsible of adding an item to the Tree under a given optional Parent.
 * If Parent is null, it is added as a Top Level Item.
 */
class FAvaOutlinerAddItem : public IAvaOutlinerAction
{
public:
	UE_AVA_INHERITS(FAvaOutlinerAddItem, IAvaOutlinerAction);

	FAvaOutlinerAddItem(const FAvaOutlinerAddItemParams& InAddItemParams);

	//~ Begin IAvaOutlinerAction
	virtual bool ShouldTransact() const override;
	virtual void Execute(FAvaOutliner& InOutliner) override;
	virtual void OnObjectsReplaced(const TMap<UObject*, UObject*>& InReplacementMap, bool bRecursive) override;
	//~ End IAvaOutlinerAction

protected:
	FAvaOutlinerAddItemParams AddParams;
};
