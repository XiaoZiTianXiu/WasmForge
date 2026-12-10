// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"

struct FMarkingMenuInvocation;
struct FToolMenuContext;

/**
 * Decides whether a marking menu trigger applies at the cursor and supplies the context its menu needs.
 * Registered through IMarkingMenusModule::RegisterContextProvider.
 */
class IMarkingMenuContextProvider
{
public:
	virtual ~IMarkingMenuContextProvider() = default;

	/** Index into InInvocation.WidgetPath.Widgets of the matched widget (higher = more specific), or INDEX_NONE. */
	virtual int32 Match(const FMarkingMenuInvocation& InInvocation) const = 0;

	/** Add context objects and command lists used to generate and execute the menu. */
	virtual void PopulateContext(const FMarkingMenuInvocation& InInvocation, FToolMenuContext& OutContext) const = 0;

	/**
	 * Fills OutContext as PopulateContext would for a cursor over this provider's widget, but from the current editor
	 * state instead of an invocation, so a menu can be previewed outside a key press.
	 * Returns false, leaving OutContext untouched, when no such widget is available or the provider does not support previews.
	 */
	virtual bool PopulatePreviewContext(FToolMenuContext& OutContext) const
	{
		return false;
	}

	/** Short user-facing text on where this provider's triggers apply, or empty. */
	virtual FText GetDescription() const
	{
		return FText::GetEmpty();
	}
};
