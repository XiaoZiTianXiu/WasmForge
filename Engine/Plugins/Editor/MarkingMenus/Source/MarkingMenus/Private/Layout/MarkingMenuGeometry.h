// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "CoreTypes.h"
#include "MarkingMenuTypes.h"
#include "Math/Vector2D.h"
#include "Misc/Optional.h"

namespace UE::MarkingMenus
{

/** Distance from the menu origin to the inner edge of the diagonal side boxes (NE, SE and NW, SW), in Slate units. */
inline constexpr float MarkingMenuDiagonalInnerX = 40.0f;

/** Distance from the menu origin to the inner edge of the E and W boxes, in Slate units. Further out than the diagonals so the menu reads as a circle, as in Maya. */
inline constexpr float MarkingMenuSideInnerX = 56.0f;

/** Vertical distance between the centers of neighboring radial rows. */
inline constexpr float MarkingMenuRowPitch = 28.0f;

/** Radial boxes are at least this wide; the session raises narrower content to it. */
inline constexpr float MarkingMenuSlotMinWidth = 80.0f;

/** Crossing this radius toward a submenu slot opens the submenu. Hovering a submenu's box also opens it while the menu is shown. */
inline constexpr float MarkingMenuSubmenuRadius = 64.0f;

/** Distance from the menu origin to the center of the first Overflow row. */
inline constexpr float MarkingMenuOverflowFirstRowY = 88.0f;

inline constexpr float MarkingMenuOverflowRowHeight = 22.0f;

/** Overflow rows extend this far to each side of the origin. */
inline constexpr float MarkingMenuOverflowHalfWidth = 100.0f;

/** Radial slot for a cursor offset from the menu origin (Slate y-down), or unset when the offset is inside InSelectionRadius. */
TOptional<EMarkingMenuSlot> GetSlotForOffset(const FVector2f& InOffset, float InSelectionRadius);

/** Unit vector for a radial slot in Slate y-down space; Overflow returns zero. */
FVector2f GetSlotDirection(EMarkingMenuSlot InSlot);

/**
 * Top-left of a radial slot's box relative to the menu origin (Slate y-down). Side boxes are pinned at their inner
 * edge (MarkingMenuSideInnerX for E and W, MarkingMenuDiagonalInnerX for the diagonals) and grow outward, N and S are
 * centered on x = 0, and each box is centered on its row. Overflow returns zero.
 */
FVector2f GetSlotBoxTopLeft(EMarkingMenuSlot InSlot, const FVector2f& InBoxSize);

/** Radial slot whose box contains an offset from the menu origin, or unset. InBoxSizes is indexed by slot and a zero size marks an empty slot. */
TOptional<EMarkingMenuSlot> GetSlotBoxForOffset(const FVector2f& InOffset, TConstArrayView<FVector2f> InBoxSizes);

/** Placement order for menus that have no direction sections. */
TConstArrayView<EMarkingMenuSlot> GetAutoLayoutOrder();

/** Center of an Overflow row relative to the menu origin (Slate y-down). */
FVector2f GetOverflowRowCenter(int32 InRow);

/** Overflow row under a cursor offset from the menu origin, or unset when the offset is outside every one of the InRowCount rows. */
TOptional<int32> GetOverflowRowForOffset(const FVector2f& InOffset, int32 InRowCount);

} // namespace UE::MarkingMenus

