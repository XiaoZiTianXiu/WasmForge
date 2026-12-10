// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/Extensions/DynamicExtensionContainer.h"
#include "MVVM/ViewModelTypeID.h"

#define UE_API SEQUENCER_API

namespace UE
{
namespace Sequencer
{

/**
 * Marker extension attached to an outliner container - e.g. a Control Rig parameter track - whose descendant
 * channel and category items represent sub-object controls rather than the bound object itself.
 *
 * FSequencer::SynchronizeExternalSelectionWithSequencerSelection consults this when mirroring the Sequencer
 * selection onto the level editor: selecting an item at or beneath a container that carries this extension must
 * not select the bound object, so its owning object binding is not resolved (picking a Control Rig control
 * channel should not select the owning skeletal-mesh actor). A normal object binding's own tracks and channels
 * carry no such marker and continue to resolve and select their actor.
 */
class FSuppressBoundObjectSelectionExtension : public IDynamicExtension
{
public:

	UE_SEQUENCER_DECLARE_VIEW_MODEL_TYPE_ID_API(UE_API, FSuppressBoundObjectSelectionExtension)
};

} // namespace Sequencer
} // namespace UE

#undef UE_API
