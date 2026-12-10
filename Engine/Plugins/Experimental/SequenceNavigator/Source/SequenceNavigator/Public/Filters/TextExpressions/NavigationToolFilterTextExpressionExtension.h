// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolFilterTextExpressionExtension.generated.h"

class FNavigationToolFilterTextExpressionContext;

namespace UE::SequenceNavigator
{

class INavigationToolFilterBar;
class FNavigationToolFilterTextExpressionContext;

}

/**
 * Derive from this class to make additional track filter text expressions available in Sequencer.
 */
UCLASS(MinimalAPI, Abstract)
class UNavigationToolFilterTextExpressionExtension : public UObject
{
	GENERATED_BODY()

public:
	/**
	 * Override to add additional Sequencer track filter text expressions.
	 * @param InOutFilterInterface The filter interface to extend
	 * @param InOutExpressionList  Expression list to add additional text expressions to
	 */
	virtual void AddFilterTextExpressionExtensions(UE::SequenceNavigator::INavigationToolFilterBar& InOutFilterInterface
		, TArray<TSharedRef<UE::SequenceNavigator::FNavigationToolFilterTextExpressionContext>>& InOutExpressionList) const
	{}
};
