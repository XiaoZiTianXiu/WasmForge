// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SpatialReadinessSignatures.h"

struct FSpatialReadinessAPIDelegates final
{
	// Constructor which binds TFunctions
	FSpatialReadinessAPIDelegates(
		FAddUnreadyVolume_Function AddUnreadyVolume,
		FRemoveUnreadyVolume_Function RemoveUnreadyVolume);

	~FSpatialReadinessAPIDelegates() = default;

	FAddUnreadyVolume_Delegate AddUnreadyVolumeDelegate;
	FRemoveUnreadyVolume_Delegate RemoveUnreadyVolumeDelegate;
};
