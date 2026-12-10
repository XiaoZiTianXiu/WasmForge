// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StaticArray.h"
#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/Optional.h"
#include "Textures/SlateIcon.h"

/** One drawn slot of the overlay. */
struct FMarkingMenuViewItem
{
	FText Label;
	FSlateIcon Icon;
	bool bEnabled = true;
	bool bChecked = false;

	/** A submenu item opens by crossing the submenu radius and is never highlighted. */
	bool bIsSubMenu = false;
};

/** Everything the overlay widget paints; the session refreshes it and the widget only reads it. */
struct FMarkingMenuViewState
{
	FVector2f OriginScreen = FVector2f::ZeroVector;
	FVector2f CursorScreen = FVector2f::ZeroVector;

	/** Slate units. */
	float SelectionRadius = 24.0f;

	bool bMenuVisible = false;

	/** Only ever a selectable (enabled) slot. */
	TOptional<EMarkingMenuSlot> HighlightedSlot;

	/** Index into Overflow; only ever a selectable row, and never set together with HighlightedSlot. */
	TOptional<int32> HighlightedOverflowRow;

	TStaticArray<TOptional<FMarkingMenuViewItem>, MarkingMenuRadialSlotCount> Slots;

	/** Each radial slot's box size, zero for an empty slot. The session measures them, so its hover test and the paint use the same boxes. */
	TStaticArray<FVector2f, MarkingMenuRadialSlotCount> SlotBoxSizes{InPlace, FVector2f::ZeroVector};

	/** In layout order. */
	TArray<FMarkingMenuViewItem> Overflow;
};
