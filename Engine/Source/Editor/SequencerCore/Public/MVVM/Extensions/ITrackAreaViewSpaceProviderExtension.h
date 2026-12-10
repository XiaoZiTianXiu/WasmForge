// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MVVM/ViewModelTypeID.h"

#define UE_API SEQUENCERCORE_API

namespace UE::Sequencer
{

class FTrackAreaViewModel;

/**
 * An extension that supplies view spaces to a track area.
 * Must exist as an immediate child of the root model to be effective.
 */
class ITrackAreaViewSpaceProviderExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, ITrackAreaViewSpaceProviderExtension)

	virtual ~ITrackAreaViewSpaceProviderExtension()= default;

	virtual void UpdateViewSpaces(FTrackAreaViewModel& TrackAreaViewModel) = 0;
};

} // namespace UE::Sequencer

#undef UE_API
