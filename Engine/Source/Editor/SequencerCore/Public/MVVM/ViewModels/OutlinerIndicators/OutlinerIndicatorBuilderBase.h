// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModels/OutlinerIndicators/IOutlinerIndicatorBuilder.h"

namespace UE::Sequencer
{

class FOutlinerIndicatorBuilderBase
	: public IOutlinerIndicatorBuilder
{
public:

	FOutlinerIndicatorBuilderBase()
	{
	}
	
public:

	bool IsItemCompatibleWithIndicator(const FCreateOutlinerColumnParams& InParams) const override { return false; }
	TSharedPtr<SWidget> CreateIndicatorWidget(const FCreateOutlinerColumnParams& InParams, const TSharedRef<ISequencerTreeViewRow>& TreeViewRow, const TSharedRef<IOutlinerColumn>& OutlinerColumn, const int32 NumCompatibleIndicators) override { return nullptr; }
};

} // namespace UE::Sequencer