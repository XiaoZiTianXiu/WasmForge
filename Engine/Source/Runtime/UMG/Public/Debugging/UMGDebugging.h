// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

#ifndef UE_WITH_UMG_DEBUGGING
#define UE_WITH_UMG_DEBUGGING (WITH_EDITOR || !(UE_BUILD_SHIPPING || UE_BUILD_TEST))
#endif

#if UE_WITH_UMG_DEBUGGING

#include "Delegates/Delegate.h"

class UUserWidget;

namespace UE::UMG
{
/**
 * Debug-only broadcasts UUserWidget raises at lifetime milestones, for tooling such as the widget lifetime recorder.
 * Compiled out of non-editor Shipping and Test builds, so no shipped game code may depend on them.
 */
class FDebugging
{
public:
	/** Grows instead of the delegate signature, so subscribers keep compiling when more context is added. */
	struct FUserWidgetLifetimeArgs
	{
		UUserWidget* UserWidget = nullptr;
	};

	DECLARE_EVENT_OneParam(FDebugging, FUserWidgetLifetimeEvent, const FUserWidgetLifetimeArgs&);

	/** NativeConstruct ran: the widget entered the Slate hierarchy. */
	static UMG_API FUserWidgetLifetimeEvent OnUserWidgetConstructed;
	static UMG_API void BroadcastUserWidgetConstructed(UUserWidget* UserWidget);

	/** NativeDestruct ran: the widget left the Slate hierarchy. */
	static UMG_API FUserWidgetLifetimeEvent OnUserWidgetDestructed;
	static UMG_API void BroadcastUserWidgetDestructed(UUserWidget* UserWidget);

	/** OnWidgetRebuilt ran: the widget's Slate tree was built. Precedes each Constructed. */
	static UMG_API FUserWidgetLifetimeEvent OnUserWidgetRebuilt;
	static UMG_API void BroadcastUserWidgetRebuilt(UUserWidget* UserWidget);
};
}

#endif // UE_WITH_UMG_DEBUGGING
