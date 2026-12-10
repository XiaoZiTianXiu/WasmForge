// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Types/ISlateMetaData.h"
#include "Types/WidgetMouseEventsDelegate.h"

/** Metadata to hold mouse event set on the SWidget */
class FSlateMouseEventsMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FSlateMouseEventsMetaData, ISlateMetaData)
	
	FPointerEventHandler MouseButtonDownHandle;
	FPointerEventHandler MouseButtonUpHandle;
	FPointerEventHandler MouseMoveHandle;
	FPointerEventHandler MouseDoubleClickHandle;
	FNoReplyPointerEventHandler MouseEnterHandler;
	FSimpleNoReplyPointerEventHandler MouseLeaveHandler;
};
