// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModelTypeID.h"
#include "MVVM/ViewModels/ViewModel.h"

#define UE_API SEQUENCER_API

namespace UE::Sequencer
{

struct FViewModelChildren;

class ITopLevelChannelHolderExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, ITopLevelChannelHolderExtension)

	virtual ~ITopLevelChannelHolderExtension()= default;

	/** Get the top-level channels for this item (used for key area iteration) */
	virtual FViewModelChildren GetTopLevelChannels() = 0;
};

} // namespace UE::Sequencer

#undef UE_API
