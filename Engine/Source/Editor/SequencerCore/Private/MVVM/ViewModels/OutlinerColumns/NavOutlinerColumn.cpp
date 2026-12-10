// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/ViewModels/OutlinerColumns/NavOutlinerColumn.h"

namespace UE::Sequencer
{

FNavOutlinerColumn::FNavOutlinerColumn()
{
	Name     = FCommonOutlinerNames::Nav;
	Label    = NSLOCTEXT("FNavOutlinerColumn", "ColumnName", "Key Navigation");
	Position = FOutlinerColumnPosition{ 10, EOutlinerColumnGroup::RightGutter };
	Layout   = FOutlinerColumnLayout{ 74.f, FMargin(0.f), HAlign_Center, VAlign_Center, EOutlinerColumnSizeMode::Fixed };
}

} // namespace UE::Sequencer
