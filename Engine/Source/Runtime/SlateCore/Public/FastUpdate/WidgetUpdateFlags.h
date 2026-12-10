// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Widget update flags for fast path. */
enum class EWidgetUpdateFlags : uint8
{
	None = 0,

	/** Widget has a tick function */
	NeedsTick = 1 << 2,

	/** Widget has an active timer that needs to update */
	NeedsActiveTimerUpdate = 1 << 3,

	/** Needs repaint because the widget is dirty */
	NeedsRepaint = 1 << 4,

	/** Needs repaint because the widget is volatile */
	NeedsVolatilePaint = 1 << 6,

	/** Needs slate prepass because the widget is volatile */
	NeedsVolatilePrepass = 1 << 7,
	
	AnyUpdate = 0xff,
};

ENUM_CLASS_FLAGS(EWidgetUpdateFlags)
