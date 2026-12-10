// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertMessageData.h"
#include "FullObjectReplicationData.generated.h"

/**
 * Full object format is a blob of serialized UObject data.
 * @see FFullObjectFormat
 */
USTRUCT()
struct FFullObjectReplicationData
{
	GENERATED_BODY()

	UPROPERTY()
	FConcertByteArray SerializedObjectData;
};