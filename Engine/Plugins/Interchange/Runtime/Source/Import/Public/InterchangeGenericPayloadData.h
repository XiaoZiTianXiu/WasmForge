// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InterchangeGenericPayloadData.generated.h"

/**
 * Base class for generic payload data. This is meant to be derived, in order to provide custom payload data
 * without having to specialize the translators to implement another payload interface.
 *
 * See UInterchangeGenericPayloadInterface.
 */
UCLASS(MinimalAPI)
class UInterchangeGenericPayloadData : public UObject
{
	GENERATED_BODY()
};