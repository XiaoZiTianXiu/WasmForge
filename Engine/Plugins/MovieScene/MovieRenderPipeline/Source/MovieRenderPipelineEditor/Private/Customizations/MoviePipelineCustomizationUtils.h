// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/StyleColors.h"
#include "Widgets/Input/SSegmentedControl.h"

namespace UE::MovieRenderPipelineEditor::Private
{
	inline const FSegmentedControlStyle& GetConfigModeSegmentedControlStyle()
	{
		static const FSegmentedControlStyle PrimaryConfigModeStyle = []()
		{
			FCheckBoxStyle ButtonStyle = FAppStyle::Get().GetWidgetStyle<FSegmentedControlStyle>("SegmentedControl").ControlStyle;
			ButtonStyle
				.SetCheckedImage(FSlateRoundedBoxBrush(FStyleColors::Primary, 4.0f))
				.SetCheckedHoveredImage(FSlateRoundedBoxBrush(FStyleColors::PrimaryHover, 4.0f))
				.SetCheckedPressedImage(FSlateRoundedBoxBrush(FStyleColors::PrimaryPress, 4.0f))
				.SetCheckedForegroundColor(FStyleColors::ForegroundHover)
				.SetCheckedHoveredForegroundColor(FStyleColors::ForegroundHover)
				.SetCheckedPressedForegroundColor(FStyleColors::ForegroundHover);

			return FSegmentedControlStyle(FAppStyle::Get().GetWidgetStyle<FSegmentedControlStyle>("SegmentedControl"))
				.SetControlStyle(ButtonStyle)
				.SetFirstControlStyle(ButtonStyle)
				.SetLastControlStyle(ButtonStyle);
		}();

		return PrimaryConfigModeStyle;
	}
}
