// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ItemProxies/INavigationToolItemProxyFactory.h"
#include "Items/NavigationToolItemProxy.h"

namespace UE::SequenceNavigator
{

/**
 * Default Template Item Proxy Factory classes to create the Item Proxy without having to write it out for all classes 
 * that don't need special behavior or custom constructors
 */
template<typename InItemProxyType, uint32 InItemProxyPriority = 0
	, typename = typename TEnableIf<TIsDerivedFrom<InItemProxyType, FNavigationToolItemProxy>::IsDerived>::Type>
class TNavigationToolItemProxyDefaultFactoryBase : public INavigationToolItemProxyFactory
{
public:
	virtual FName GetItemProxyTypeName() const override
	{
		return Sequencer::TAutoRegisterViewModelTypeID<InItemProxyType>::GetTypeTable().GetTypeName();
	}

protected:
	template<typename... InArgTypes>
	TSharedRef<FNavigationToolItemProxy> DefaultCreateItemProxy(InArgTypes&&... InArgs)
	{
		const TSharedRef<FNavigationToolItemProxy> ItemProxy = MakeShared<InItemProxyType>(Forward<InArgTypes>(InArgs)...);
		ItemProxy->SetPriority(InItemProxyPriority);
		return ItemProxy;
	}
};

template<typename InItemProxyType, uint32 InItemProxyPriority = 0
	, typename = typename TEnableIf<TIsDerivedFrom<InItemProxyType, FNavigationToolItemProxy>::IsDerived>::Type>
class TNavigationToolItemProxyDefaultFactory : public TNavigationToolItemProxyDefaultFactoryBase<InItemProxyType, InItemProxyPriority>
{
public:
	virtual TSharedPtr<FNavigationToolItemProxy> CreateItemProxy(INavigationTool& InTool, const FNavigationToolViewModelPtr& InParentItem) override
	{
		return this->DefaultCreateItemProxy(InTool, InParentItem);
	}
};

} // namespace UE::SequenceNavigator
