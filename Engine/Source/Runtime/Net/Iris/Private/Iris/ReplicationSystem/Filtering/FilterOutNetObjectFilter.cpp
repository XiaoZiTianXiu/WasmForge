// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Iris/ReplicationSystem/Filtering/FilterOutNetObjectFilter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FilterOutNetObjectFilter)

void UFilterOutNetObjectFilter::Filter(FNetObjectFilteringParams& Params)
{
	// Filter out everything
	Params.OutAllowedObjects.ClearAllBits();
}
