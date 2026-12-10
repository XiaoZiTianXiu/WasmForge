// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerItemAction.h"
#include "Item/AvaOutlinerItemParameters.h"

/**
 * Item Action responsible of removing/unregistering Items from the Tree
 */
class FAvaOutlinerRemoveItem : public IAvaOutlinerAction
{
public:
	UE_AVA_INHERITS(FAvaOutlinerRemoveItem, IAvaOutlinerAction);

	FAvaOutlinerRemoveItem(const FAvaOutlinerRemoveItemParams& InRemoveItemParams);

	//~ Begin IAvaOutlinerAction
	virtual void Execute(FAvaOutliner& InOutliner) override;
	virtual void OnObjectsReplaced(const TMap<UObject*, UObject*>& InReplacementMap, bool bRecursive) override;
	//~ End IAvaOutlinerAction

protected:
	FAvaOutlinerRemoveItemParams RemoveParams;
};
