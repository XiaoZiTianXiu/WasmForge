// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnBase.h"

class SHorizontalBox;

namespace UE::Sequencer
{

/**
 * A column for showing various decorators on the presence of features (e.g. conditions, time warp) on that row.
 */
class FOutlinerIndicatorColumn
	: public FOutlinerColumnBase
{
public:

	FOutlinerIndicatorColumn();

	bool IsItemCompatibleWithColumn(const FCreateOutlinerColumnParams& InParams) const override;
	TSharedPtr<SWidget> CreateColumnWidget(const FCreateOutlinerColumnParams& InParams, const TSharedRef<ISequencerTreeViewRow>& TreeViewRow) override;

private:
	TSharedPtr<SHorizontalBox> ColumnWidget;
};

} // namespace UE::Sequencer