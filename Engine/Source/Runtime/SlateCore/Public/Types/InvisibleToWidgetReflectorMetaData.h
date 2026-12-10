// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtr.h"
#include "Types/ISlateMetaData.h"

/**
 * When using the widget reflector, it may be necessary to make some widgets non-pickable, like the debug canvas.
 */
class FInvisibleToWidgetReflectorMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FInvisibleToWidgetReflectorMetaData, ISlateMetaData)

	FInvisibleToWidgetReflectorMetaData()
	{
	}
};
