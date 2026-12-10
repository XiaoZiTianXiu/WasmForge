// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Columns/INavigationToolColumn.h"
#include "Items/NavigationToolItem.h"

#define UE_API SEQUENCENAVIGATOR_API

namespace UE::SequenceNavigator
{

/** Base Navigation Tool Column to extend from */
class FNavigationToolColumn
	: public Sequencer::FViewModel
	, public INavigationToolColumn
{
public:
	UE_SEQUENCER_DECLARE_CASTABLE_API(UE_API, FNavigationToolColumn
		, Sequencer::FViewModel, INavigationToolColumn)
};

} // namespace UE::SequenceNavigator

#undef UE_API
