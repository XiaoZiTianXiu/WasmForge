// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnBase.h"

namespace UE::Sequencer
{

class FKeyFrameOutlinerColumn
	: public FOutlinerColumnBase
{
public:

	SEQUENCERCORE_API FKeyFrameOutlinerColumn();

	bool IsColumnVisibleByDefault() const override;
};

} // namespace UE::Sequencer