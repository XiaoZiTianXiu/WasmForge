// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Gesture/MarkingMenuGestureRecognizer.h"
#include "Input/MarkingMenuInputHost.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/MarkingMenuViewState.h"

/** One open marking menu: the invocation, the generated menu, its layout, the recognizer and the view state. */
class FMarkingMenuSession
{
public:
	/**
	 * InGeneratedMenu may be null; when set it is kept alive for the session so its context objects stay valid.
	 * bInStartVisual skips the hold delay, for a menu that replaces one already drawn.
	 * InLayoutResolver lays out each submenu the session opens, so customization applies there too; when unset,
	 * submenus use plain ResolveLayout.
	 */
	FMarkingMenuSession(const FMarkingMenuInvocation& InInvocation, UToolMenu* InGeneratedMenu, FMarkingMenuLayout InLayout, const FMarkingMenuInputSettings& InSettings, double InStartTime, bool bInStartVisual = false, TFunction<FMarkingMenuLayout(const UToolMenu&)> InLayoutResolver = nullptr);

	/** InScreenPosition is in screen pixels; it is converted to Slate units with the invocation's DPI scale. */
	void UpdateCursor(const FVector2f& InScreenPosition, double InTime);
	/** Advances the recognizer, then tries the submenu under a resting cursor once per shown pause that lasted the hold delay. */
	void Tick(double InTime);

	/**
	 * True for the rest of the session once the cursor has left the dead zone or a submenu has opened. A submenu
	 * restarts the gesture at the cursor, but reaching it took a move past the dead zone.
	 */
	bool HasLeftDeadZone() const;

	/** True once the recognizer is in visual mode. */
	bool IsMenuVisible() const;

	/** Item under the cursor if it is enabled and not a submenu, else nullptr. In visual mode an Overflow row takes precedence over a radial box, which takes precedence over the direction slot. Re-checked on every call. */
	const FMarkingMenuItem* GetSelectableItem() const;

	const FMarkingMenuInvocation& GetInvocation() const;

	/** The generated menu the session keeps alive; may be null. */
	UToolMenu* GetGeneratedMenu() const;

	TSharedRef<const FMarkingMenuViewState> GetViewState() const;

private:
	/** The item under the cursor and where it sits; Item is null when nothing selectable is under it. */
	struct FSelection
	{
		const FMarkingMenuItem* Item = nullptr;
		TOptional<EMarkingMenuSlot> Slot;
		TOptional<int32> OverflowRow;
	};

	FSelection FindSelection() const;

	/**
	 * The radial slot whose box is under the cursor, if any. Unset outside visual mode, where boxes are not drawn, and
	 * inside the selection radius, so the center stays neutral. Uses the box sizes of the last RefreshViewState.
	 */
	TOptional<EMarkingMenuSlot> GetSlotBoxUnderCursor() const;

	/** The Overflow row under the cursor, if any. Unset outside visual mode, where rows are not drawn. */
	TOptional<int32> GetOverflowRowUnderCursor() const;

	/**
	 * Replaces the menu with the submenu of the slot under the cursor: a hovered box in visual mode, else the highlighted
	 * slot once the cursor is past the submenu radius. Never while an Overflow row is under the cursor. An enabled item with
	 * a SubMenuName opens that menu by name with the current menu's context; others open a ToolMenus submenu.
	 * While the menu is shown, a submenu at S waits for a rest of the hold delay when the menu has Overflow entries, so a
	 * drag through S reaches them. It runs after each cursor update, and from Tick once per shown pause that lasted the
	 * hold delay, for a cursor resting on a box.
	 */
	void TryOpenSubMenu(double InTime);

	void RefreshViewState();

	FMarkingMenuInvocation Invocation;
	TStrongObjectPtr<UToolMenu> GeneratedMenu;
	FMarkingMenuLayout Layout;
	FMarkingMenuGestureSettings GestureSettings;
	FMarkingMenuGestureRecognizer Recognizer;
	TSharedRef<FMarkingMenuViewState> ViewState;
	FVector2f CursorScreen = FVector2f::ZeroVector;
	float DPIScale = 1.0f;

	/** Set once TryOpenSubMenu replaced the menu; the recognizer forgets its dead-zone exit when it restarts there. */
	bool bHasOpenedSubMenu = false;

	/** Start of the last pause Tick tried a submenu for, so one pause is tried once. A submenu restarts the recognizer, which starts a new pause. */
	TOptional<double> TriedPauseStartTime;

	TFunction<FMarkingMenuLayout(const UToolMenu&)> LayoutResolver;
};
