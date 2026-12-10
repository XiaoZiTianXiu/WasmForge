// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/MarkingMenuItemBox.h"

#include "Fonts/FontMeasure.h"
#include "Math/UnrealMathUtility.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateBrush.h"
#include "Textures/SlateIcon.h"
#include "Widgets/MarkingMenuViewState.h"

namespace UE::MarkingMenus::Private
{

FSlateFontInfo GetMarkingMenuItemFont()
{
	return FAppStyle::GetFontStyle("NormalFont");
}

FVector2f MeasureMarkingMenuItemBox(const FMarkingMenuViewItem& InItem, const FSlateFontMeasure& InFontMeasure, const FSlateFontInfo& InFont)
{
	const FSlateBrush* IconBrush = InItem.Icon.IsSet() ? InItem.Icon.GetOptionalIcon() : nullptr;
	const float IconWidth = IconBrush != nullptr ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
	const float CheckWidth = InItem.bChecked ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
	const float ArrowWidth = InItem.bIsSubMenu ? MarkingMenuItemIconSize + MarkingMenuItemIconLabelGap : 0.0f;
	const FVector2f LabelSize = InFontMeasure.Measure(InItem.Label, InFont);
	return FVector2f(IconWidth + LabelSize.X + CheckWidth + ArrowWidth + 2.0f * MarkingMenuItemPaddingX, FMath::Max(MarkingMenuItemIconSize, LabelSize.Y) + 2.0f * MarkingMenuItemPaddingY);
}

float GetMarkingMenuItemContentLeft(float InBoxWidth, float InContentWidth, float InTrailingWidth)
{
	const float CenteredLeft = (InBoxWidth - InContentWidth) * 0.5f;
	const float LatestLeftClearOfTrailing = InBoxWidth - MarkingMenuItemPaddingX - InTrailingWidth - InContentWidth;
	return FMath::Max(MarkingMenuItemPaddingX, FMath::Min(CenteredLeft, LatestLeftClearOfTrailing));
}

} // namespace UE::MarkingMenus::Private
