// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Templates/Function.h"
#include "Delegates/IDelegateInstance.h"

#define UE_API SEQUENCERWIDGETS_API

class SWidget;
class SWindow;
struct FKeyEvent;
struct FPointerEvent;

/**
 * FPendingWidgetFocus is a utility class that stores a pending focus function when a SWidget is hovered over.
 * It aims to provide a way to focus on a widget without having to actually click on it. 
 * The focus function is stored on the mouse enter event and will only be executed if a key down event is sent while the widget is hovered.
 * If the mouse leave event is called without any key down event having been called, the function is reset and the focus is not modified at all.
 *
 * The pending focus is limited to the active window. Since Slate can hover widgets in background windows, the focus is only applied if
 * the hovered widget still belongs to the active window when the key is pressed. This prevents hovering over a background window from
 * stealing focus on the next key press.
 *
 * The widget currently focused keeps the focus as soon as one of the filters given at construction claims it, each filter only
 * answering for the widgets it recognizes. MakeNoTextEdit builds a filter per editable text widget, keeping the focus only for
 * the keys that widget would accept: a numeric field (a SSpinBox for instance) still lets through the letters it cannot type.
 */

class FPendingWidgetFocus : public TSharedFromThis<FPendingWidgetFocus>
{
public:

	/** Tells whether InFocusedWidget should be left the focus rather than have it stolen for InKeyEvent. */
	using FKeepFocusFilter = TFunction<bool(const SWidget& InFocusedWidget, const FKeyEvent& InKeyEvent)>;

	FPendingWidgetFocus() = default;
	UE_API FPendingWidgetFocus(TArray<FKeepFocusFilter> InFiltersKeepingFocus);

	static UE_API FPendingWidgetFocus MakeNoTextEdit();
	
	UE_API ~FPendingWidgetFocus();

	UE_API void Enable(const bool InEnabled);
	UE_API bool IsEnabled() const;

	UE_API void SetPendingFocusIfNeeded(const TWeakPtr<SWidget>& InWidget);
	UE_API void ResetPendingFocus();

private:
	
	UE_API void OnPreInputKeyDown(const FKeyEvent& InKeyEvent);
	UE_API void OnPreInputButtonDown(const FPointerEvent&);
	UE_API bool CanFocusBeStolen(const FKeyEvent& InKeyEvent) const;

	TFunction<void()> PendingFocusFunction;
	FDelegateHandle PreInputKeyDownHandle;
	FDelegateHandle PreInputButtonDownHandle;
	TWeakPtr<SWindow> PendingFocusWindow;

	TArray<FKeepFocusFilter> KeepingFocus;
};

#undef UE_API
