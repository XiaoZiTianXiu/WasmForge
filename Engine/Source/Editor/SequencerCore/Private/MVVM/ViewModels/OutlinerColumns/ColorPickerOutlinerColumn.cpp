// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/ViewModels/OutlinerColumns/ColorPickerOutlinerColumn.h"

namespace UE::Sequencer
{

FColorPickerOutlinerColumn::FColorPickerOutlinerColumn()
{
	Name     = FCommonOutlinerNames::ColorPicker;
	Label    = NSLOCTEXT("FColorPickerOutlinerColumn", "ColorPickerColumnColorPicker", "Color Picker");
	Position = FOutlinerColumnPosition{ 30, EOutlinerColumnGroup::RightGutter };
	Layout   = FOutlinerColumnLayout{ 6.f, FMargin(0.f), HAlign_Fill, VAlign_Fill, EOutlinerColumnSizeMode::Fixed, EOutlinerColumnFlags::None };
}

} // namespace UE::Sequencer
