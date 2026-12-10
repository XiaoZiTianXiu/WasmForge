// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "WidgetFocusUtils.h"

#define UE_API DATAFLOWEDITOR_API

class SWidget;
class UObject;
struct FPropertyChangedEvent;

/**
 * Makes a Dataflow editor panel the pending keyboard focus while the mouse hovers over it, so that
 * the panel's shortcuts work without having to click into it first.
 * This matters most where the graph and the viewports bind the same key, F being Zoom To Fit Graph in one and Focus On Selection in the other.
 *
 * Wraps FPendingWidgetFocus: the focus is only taken on the next key press, and is dropped again on mouse leave or on any mouse button press,
 * so hovering on its own never changes the focus.
 *
 * Each panel owns one instance and follows UDataflowEditorOptions::bPendingFocusOnHover on its own rather than being enabled by the toolkit,
 * which keeps panels created later (subgraph tabs) working without extra plumbing.
 */
class FDataflowPendingWidgetFocus
{
public:
	UE_API FDataflowPendingWidgetFocus();
	UE_API ~FDataflowPendingWidgetFocus();

	FDataflowPendingWidgetFocus(const FDataflowPendingWidgetFocus&) = delete;
	FDataflowPendingWidgetFocus& operator=(const FDataflowPendingWidgetFocus&) = delete;

	/** Make InWidget the pending focus, taken on the next key press. Call from OnMouseEnter. */
	UE_API void SetPendingFocusIfNeeded(const TWeakPtr<SWidget>& InWidget);

	/** Drop the pending focus, leaving the focus where it is. Call from OnMouseLeave. */
	UE_API void ResetPendingFocus();

private:
	void OnEditorOptionsChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent);

	FPendingWidgetFocus PendingFocus;

	FDelegateHandle EditorOptionsChangedHandle;
};

#undef UE_API
