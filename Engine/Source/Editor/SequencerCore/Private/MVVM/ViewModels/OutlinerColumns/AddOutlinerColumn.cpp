// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/ViewModels/OutlinerColumns/AddOutlinerColumn.h"

namespace UE::Sequencer
{

FAddOutlinerColumn::FAddOutlinerColumn()
{
	Name     = FCommonOutlinerNames::Add;
	Label    = NSLOCTEXT("FAddOutlinerColumn", "AddColumnAdd", "Add");
	Position = FOutlinerColumnPosition{ 20, EOutlinerColumnGroup::Center };
	Layout   = FOutlinerColumnLayout{ 14.f, FMargin(4.f, 0.f), HAlign_Center, VAlign_Center, EOutlinerColumnSizeMode::Fixed, EOutlinerColumnFlags::None };
}

} // namespace UE::Sequencer
