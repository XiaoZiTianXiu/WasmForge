// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Fonts/SlateFontInfo.h"
#include "Math/Vector2D.h"

struct FMarkingMenuViewItem;
class FSlateFontMeasure;

namespace UE::MarkingMenus::Private
{

inline constexpr float MarkingMenuItemIconSize = 16.0f;
inline constexpr float MarkingMenuItemIconLabelGap = 4.0f;
inline constexpr float MarkingMenuItemPaddingX = 8.0f;
inline constexpr float MarkingMenuItemPaddingY = 4.0f;

/** The font item labels are measured and drawn with. The session measures boxes and the widget paints them, so both need the same one. */
FSlateFontInfo GetMarkingMenuItemFont();

/** Size of an item's box: icon, label, check and submenu arrow, plus padding. It has no minimum width. */
FVector2f MeasureMarkingMenuItemBox(const FMarkingMenuViewItem& InItem, const FSlateFontMeasure& InFontMeasure, const FSlateFontInfo& InFont);

/**
 * Left offset, from the box's left edge, of an item's content group (icon plus label). The group is centered in the box,
 * shifted left to clear the trailing check and arrow, and never starts inside the left padding.
 */
float GetMarkingMenuItemContentLeft(float InBoxWidth, float InContentWidth, float InTrailingWidth);

} // namespace UE::MarkingMenus::Private
