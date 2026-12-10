// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Application/ActiveTimerHandle.h"
#include "Types/ISlateMetaData.h"

namespace UE::Slate
{

/** Metadata that holds the active timer content for a widget. */
class FActiveTimersMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FActiveTimersMetaData, ISlateMetaData)

	/** The list of active timer handles for this widget. */
	TArray<TSharedRef<FActiveTimerHandle>> ActiveTimers;
};

}