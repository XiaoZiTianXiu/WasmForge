// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/ISlateMetaData.h"
#include "Containers/Array.h"
#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnTypes.h"

namespace UE::Sequencer
{

struct FOutlinerHeaderRowWidgetMetaData : ISlateMetaData
{
	SLATE_METADATA_TYPE(FOutlinerHeaderRowWidgetMetaData, ISlateMetaData)

	TArray<FOutlinerColumnLayout> Columns;
};

} // namespace UE::Sequencer