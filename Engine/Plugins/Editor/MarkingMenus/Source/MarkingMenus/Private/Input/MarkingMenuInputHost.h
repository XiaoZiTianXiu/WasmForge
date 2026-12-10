// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/MarkingMenuViewState.h"

class SWindow;

/** Gesture tuning read from the user settings, before DPI scaling. */
struct FMarkingMenuInputSettings
{
	double HoldDelaySeconds = 0.2;
	float DeadZone = 8.0f;
	float SelectionRadius = 24.0f;
};

/**
 * Everything the input state machine needs from Slate and the editor. A seam so the state machine
 * can be driven by a fake host in tests.
 */
class IMarkingMenuInputHost
{
public:
	virtual ~IMarkingMenuInputHost() = default;

	virtual double GetCurrentTime() const = 0;

	/** The MarkingMenus.Enabled kill switch. */
	virtual bool IsMarkingMenuEnabled() const = 0;

	virtual FMarkingMenuInputSettings GetInputSettings() const = 0;

	/**
	 * The user's customization for InMenuName, or null. The pointer may point into live settings, so use it right away
	 * (during layout resolution) and never store it.
	 */
	virtual const FMarkingMenuCustomization* FindMenuCustomization(FName InMenuName) const = 0;

	/**
	 * The user's override for the trigger named InTriggerName, or null. The pointer may point into live settings, so
	 * use it right away and never store it.
	 */
	virtual const FMarkingMenuTriggerOverride* FindTriggerOverride(FName InTriggerName) const = 0;

	/** True when InMenuName is one of the user's custom menus, which open with user entries alone. */
	virtual bool IsCustomMenu(FName InMenuName) const = 0;

	virtual bool IsTextEntryFocused() const = 0;
	virtual bool IsModalOrMenuOpen() const = 0;

	/**
	 * True when any widget has mouse capture or a mouse button other than InIgnoredButton is down. A mouse press passes
	 * its own button because Slate records the press before input preprocessors see it; key presses pass EKeys::Invalid.
	 */
	virtual bool IsMouseBusy(const FKey& InIgnoredButton) const = 0;

	virtual bool IsApplicationActive() const = 0;
	virtual FVector2f GetCursorScreenPosition() const = 0;
	virtual FMarkingMenuInvocation MakeInvocation(const FVector2f& InScreenPosition) const = 0;

	/** Re-sends the trigger key-down that was withheld while arming. There is no key-up counterpart: the real key-up is let through instead. */
	virtual void ReplayKeyDown(const FKeyEvent& InKeyEvent) = 0;

	virtual void ShowMenuOverlay(const TSharedRef<SWindow>& InWindow, const TSharedRef<const FMarkingMenuViewState>& InViewState) = 0;
	virtual void HideMenuOverlay() = 0;
};
