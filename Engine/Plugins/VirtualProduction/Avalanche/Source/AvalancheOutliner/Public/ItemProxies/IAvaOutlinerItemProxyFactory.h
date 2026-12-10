// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerDefines.h"
#include "Templates/SharedPointer.h"

class FAvaOutlinerItemProxy;
class FName;
class IAvaOutliner;

/**
 * Item Proxy Factories are the classes that instance or get the existing Outliner Item Proxies for a given Item
 * @see IAvaOutlinerItemProxy
 */
class IAvaOutlinerItemProxyFactory
{
public:
	virtual ~IAvaOutlinerItemProxyFactory() = default;

	/** Gets the Type Name of the Item Proxy the Factory creates */
	virtual FName GetItemProxyTypeName() const = 0;

	/** Returns a newly created instance of the Relevant Item Proxy if successful */
	virtual TSharedPtr<FAvaOutlinerItemProxy> CreateItemProxy(IAvaOutliner& InOutliner, const FAvaOutlinerItemPtr& InParentItem) = 0;
};
