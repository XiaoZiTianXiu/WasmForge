// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"

/**
 * A generic interface that represents a Filter of ItemType.
 */
template< typename TItemType >
class IFilter
{
public:
	typedef TItemType ItemType;

	virtual ~IFilter()= default;
	
	/** Convenience function for identifying types of filter in logging, telemetry, etc. */
	virtual FString GetName() const { return FString{}; };

	/** Returns whether the specified Item passes the Filter's restrictions */
	virtual bool PassesFilter( TItemType InItem ) const = 0;

	/** Broadcasts anytime the restrictions of the Filter changes */
	DECLARE_EVENT( IFilter<TItemType>, FChangedEvent );
	virtual FChangedEvent& OnChanged() = 0;
};
