// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SlateCoreDelegates.h"

/** Private broadcasting side of FSlateCoreDelegates */
namespace UE::SlateCore::Private
{
	inline FSlateCoreDelegates::FOnWidgetInvalidated OnWidgetInvalidatedDelegate;
	inline FSlateCoreDelegates::FOnBeginWidgetPaint OnBeginWidgetPaintDelegate;
	inline FSlateCoreDelegates::FOnEndWindowPaint OnEndWindowPaintDelegate;

	inline void BroadcastWidgetInvalidated(const FSlateWidgetInvalidatedArgs& Args)
	{
		if (OnWidgetInvalidatedDelegate.IsBound())
		{
			OnWidgetInvalidatedDelegate.Broadcast(Args);
		}
	}

	inline void BroadcastBeginWidgetPaint(const FSlateBeginWidgetPaintArgs& Args)
	{
		if (OnBeginWidgetPaintDelegate.IsBound())
		{
			OnBeginWidgetPaintDelegate.Broadcast(Args);
		}
	}

	inline void BroadcastEndWindowPaint(const FSlateEndWindowPaintArgs& Args)
	{
		if (OnEndWindowPaintDelegate.IsBound())
		{
			OnEndWindowPaintDelegate.Broadcast(Args);
		}
	}
}
