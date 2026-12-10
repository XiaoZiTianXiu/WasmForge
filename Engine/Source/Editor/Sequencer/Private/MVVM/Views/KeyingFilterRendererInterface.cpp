// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Views/KeyingFilterRendererInterface.h"
#include "Filters/SequencerFilterData.h"

namespace UE::Sequencer
{

FKeyingFilterRendererInterface::FKeyingFilterRendererInterface(const FSequencerFilterData& InKeyingFilterData)
	: KeyingFilterData(InKeyingFilterData)
{
}

bool FKeyingFilterRendererInterface::IsOutlinerItemFilteredOut(const TViewModelPtr<IOutlinerExtension>& InOutlinerItem) const
{
	// Isolation is view only, so isolated away rows still key and must still draw their keys
	return KeyingFilterData.IsFilteredOut(InOutlinerItem);
}

} // namespace UE::Sequencer
